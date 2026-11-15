#include <imgui.h>
#include <cstdio>
#include <deque>
#include <vector>
#include <string>

#include <glm/gtc/quaternion.hpp>

#include <Game.h>
#include <Math.hpp>
#include <Input.h>
#include <Random.h>
#include <Alignment.h>
#include <FileUtils.h>
#include <MeshProcessor.h>
#include <VoxelVolumeData.h>

#include <Renderer/Renderer.h>

#include <Importer/GltfImporter.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Mesh.h>
#include <Components/SkinnedMesh.h>
#include <Components/Camera.h>
#include <Components/Transform.h>
#include <Components/ScreenCoordinates.h>
#include <Components/Text.h>
#include <Components/VectorBillboard.h>

/* The path is a chain of straight runs, each one ends in a corner tile turning left or right */
#define TILE_LENGTH 4.0f
#define PATH_WIDTH 3.0f
#define LANE_WIDTH 1.0f
#define GAP_LENGTH 2.2f
#define MIN_RUN_TILES 6
#define MAX_RUN_TILES 11
#define FIRST_RUN_TILES 10
#define RUNS_AHEAD 3
#define OBSTACLE_CHANCE 0.55f

#define START_SPEED 7.0f
#define MAX_SPEED 17.0f
#define ACCELERATION 0.15f
#define GRAVITY 16.0f
#define JUMP_SPEED 6.0f
#define SLIDE_TIME 0.75f
#define LANE_CHANGE_SPEED 9.0f
#define TURN_WINDOW 5.0f // how far before the corner's center a turn can be pressed
#define FALL_TIME 1.2f

/* Sizes are made for the fox, which is about 0.8 tall and 1.55 long */
#define FOX_FRONT 0.6f
#define FOX_BACK 0.3f
#define FOX_SLIDE_DROP 0.3f
#define LOW_WALL_HEIGHT 0.45f
#define BAR_BOTTOM 0.5f
#define CRATE_SIZE 0.9f
#define COIN_SIZE 0.3f
#define COIN_HEIGHT 0.5f
#define COIN_VALUE 10

#define CAMERA_DISTANCE 4.5f
#define CAMERA_HEIGHT 2.3f

namespace sf
{
	namespace Game
	{
		enum class Turn { Left, Right };
		enum class ObstacleType { LowWall, Bar, Gap, Crate };
		enum class State { Running, Falling, GameOver };

		struct Obstacle
		{
			ObstacleType type;
			float s; // center, as distance from the start of the run
			float halfDepth;
			float x; // crates only
		};

		struct Coin
		{
			Entity entity;
			float s, x, y;
		};

		/* What the player pressed this frame, or what the autopilot chose */
		struct Controls
		{
			bool left = false;
			bool right = false;
			bool jump = false;
			bool slide = false;
		};

		struct Run
		{
			glm::vec3 start;
			glm::vec3 direction;
			Turn turn;
			float cornerS; // distance from the start to the center of the corner tile
			std::vector<Obstacle> obstacles;
			std::vector<Coin> coins;
			std::vector<Entity> entities;
		};

		Scene scene;
		Entity fox, cameraObject;
		Entity scoreText, messageText, hintText;
		Entity ground;

		Buffer::Layout worldVertexLayout = Buffer::Layout({
			Buffer::Component::Position,
			Buffer::Component::Normal
		});
		Buffer::Layout foxVertexLayout = Buffer::Layout({
			Buffer::Component::BoneIndices,
			Buffer::Component::BoneWeights,
			Buffer::Component::Position,
			Buffer::Component::UV,
			Buffer::Component::AO
		});

		Material worldMaterial;
		Material foxMaterial;
		MeshData tileMesh, tileEdgeMesh, cornerMesh, endWallMesh;
		MeshData lowWallMesh, barMesh, crateMesh;
		MeshData pillarMeshes[2];
		MeshData groundMesh;
		SkeletonData* foxSkeleton = nullptr;
		MeshData* foxMesh = nullptr;
		uint32_t foxBlendSpace;
		std::vector<float> foxWeights;
		VectorGraphic coinGraphic;

		const glm::vec3 stoneColors[2] = { { 0.74f, 0.67f, 0.55f }, { 0.64f, 0.58f, 0.48f } };
		const glm::vec3 cornerColor = { 0.8f, 0.71f, 0.5f };
		const glm::vec3 pillarColor = { 0.68f, 0.63f, 0.54f };
		const glm::vec3 wallColor = { 0.55f, 0.5f, 0.43f };
		const glm::vec3 lowWallColor = { 0.6f, 0.45f, 0.35f };
		const glm::vec3 barColor = { 0.42f, 0.28f, 0.15f };
		const glm::vec3 crateColor = { 0.62f, 0.4f, 0.2f };
		const glm::vec3 groundColor = { 0.3f, 0.42f, 0.24f };
		const glm::vec3 foxColor = { 213.0f / 255.0f, 119.0f / 255.0f, 5.0f / 255.0f };
		const char* fontPath = "assets/examples/mE5BOuZKGln_Ex0uYKpIaw.ttf";

		std::deque<Run> runs;
		uint32_t currentRun;
		Turn lastTurn;
		uint32_t sameTurnCount;

		State state;
		float s, x, y, verticalSpeed, speed;
		float slideTimer, fallTimer, crouch, runTime;
		float distance;
		uint32_t coins;
		int targetLane;
		bool grounded, turnQueued;
		bool autopilot = false;
		float gameOverTime;
		glm::quat foxRotation;
		glm::vec3 cameraDirection, cameraPosition;

		char scoreString[128];
		char messageString[128];

		/* Box meshes with normals, the path's pieces need sizes a uniform scale can't give */
		struct BoxMeshBuilder
		{
			std::vector<glm::vec3> positions;
			std::vector<glm::vec3> normals;
			std::vector<uint32_t> indices;

			void AddBox(const glm::vec3& min, const glm::vec3& max)
			{
				glm::vec3 center = (min + max) * 0.5f;
				glm::vec3 halfSize = (max - min) * 0.5f;
				/* Normal and two axes with u x v = normal, so the corners are counter clockwise seen from outside */
				const glm::vec3 faces[6][3] = {
					{ { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
					{ { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
					{ { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },
					{ { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
					{ { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },
					{ { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } } };
				for (const glm::vec3* face : faces)
				{
					uint32_t first = (uint32_t) positions.size();
					glm::vec3 faceCenter = center + face[0] * halfSize;
					glm::vec3 u = face[1] * halfSize;
					glm::vec3 v = face[2] * halfSize;
					positions.insert(positions.end(), { faceCenter - u - v, faceCenter + u - v, faceCenter + u + v, faceCenter - u + v });
					normals.insert(normals.end(), 4, face[0]);
					indices.insert(indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 });
				}
			}

			void Build(MeshData& mesh)
			{
				uint8_t* vertexBuffer = new uint8_t[positions.size() * worldVertexLayout.GetSize()];
				for (uint32_t i = 0; i < positions.size(); i++)
				{
					*worldVertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Position, i) = positions[i];
					*worldVertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Normal, i) = normals[i];
				}
				mesh.Create(worldVertexLayout, vertexBuffer, (uint32_t) positions.size(), indices);
			}
		};

		void CreateBoxMesh(MeshData& mesh, const glm::vec3& min, const glm::vec3& max)
		{
			BoxMeshBuilder builder;
			builder.AddBox(min, max);
			builder.Build(mesh);
		}

		/* Meshes are in path space, x goes across the path, y up and -z along it like the engine's forward */
		void CreateMeshes()
		{
			CreateBoxMesh(tileMesh, { -PATH_WIDTH * 0.5f, -0.6f, -TILE_LENGTH * 0.5f }, { PATH_WIDTH * 0.5f, 0.0f, TILE_LENGTH * 0.5f });
			float edgeLength = (TILE_LENGTH - GAP_LENGTH) * 0.5f;
			CreateBoxMesh(tileEdgeMesh, { -PATH_WIDTH * 0.5f, -0.6f, -edgeLength * 0.5f }, { PATH_WIDTH * 0.5f, 0.0f, edgeLength * 0.5f });
			CreateBoxMesh(cornerMesh, { -PATH_WIDTH * 0.5f, -0.6f, -PATH_WIDTH * 0.5f }, { PATH_WIDTH * 0.5f, 0.0f, PATH_WIDTH * 0.5f });
			CreateBoxMesh(endWallMesh, { -PATH_WIDTH * 0.5f - 0.6f, -0.6f, -0.3f }, { PATH_WIDTH * 0.5f + 0.6f, 2.6f, 0.3f });
			CreateBoxMesh(lowWallMesh, { -PATH_WIDTH * 0.5f, 0.0f, -0.2f }, { PATH_WIDTH * 0.5f, LOW_WALL_HEIGHT, 0.2f });
			CreateBoxMesh(crateMesh, glm::vec3(-CRATE_SIZE * 0.5f, 0.0f, -CRATE_SIZE * 0.5f), glm::vec3(CRATE_SIZE * 0.5f, CRATE_SIZE, CRATE_SIZE * 0.5f));
			{
				BoxMeshBuilder builder;
				builder.AddBox({ -PATH_WIDTH * 0.5f - 0.1f, BAR_BOTTOM, -0.15f }, { PATH_WIDTH * 0.5f + 0.1f, BAR_BOTTOM + 0.3f, 0.15f });
				builder.AddBox({ -PATH_WIDTH * 0.5f - 0.3f, 0.0f, -0.2f }, { -PATH_WIDTH * 0.5f + 0.0f, BAR_BOTTOM + 0.5f, 0.2f });
				builder.AddBox({ PATH_WIDTH * 0.5f + 0.0f, 0.0f, -0.2f }, { PATH_WIDTH * 0.5f + 0.3f, BAR_BOTTOM + 0.5f, 0.2f });
				builder.Build(barMesh);
			}
			const float pillarHeights[2] = { 1.4f, 3.2f };
			for (uint32_t i = 0; i < 2; i++)
			{
				BoxMeshBuilder builder;
				builder.AddBox({ -0.3f, -8.0f, -0.3f }, { 0.3f, pillarHeights[i], 0.3f });
				builder.AddBox({ -0.42f, pillarHeights[i], -0.42f }, { 0.42f, pillarHeights[i] + 0.25f, 0.42f });
				builder.Build(pillarMeshes[i]);
			}
			CreateBoxMesh(groundMesh, { -400.0f, -13.0f, -400.0f }, { 400.0f, -12.0f, 400.0f });
		}

		/* Quadratic curves approximating a circle, close enough with 8 segments */
		void AddCircle(std::vector<VectorGraphic::Curve>& curves, const glm::vec2& center, float radius)
		{
			const uint32_t segmentCount = 8;
			float halfSegmentAngle = Math::Pi / (float) segmentCount;
			for (uint32_t i = 0; i < segmentCount; i++)
			{
				float a0 = halfSegmentAngle * 2.0f * (float) i;
				float a1 = halfSegmentAngle * 2.0f * (float) (i + 1);
				float controlRadius = radius / glm::cos(halfSegmentAngle);
				curves.push_back({
					center + radius * glm::vec2(glm::cos(a0), glm::sin(a0)),
					center + controlRadius * glm::vec2(glm::cos(a0 + halfSegmentAngle), glm::sin(a0 + halfSegmentAngle)),
					center + radius * glm::vec2(glm::cos(a1), glm::sin(a1)) });
			}
		}

		void CreateCoinGraphic(VectorGraphic& graphic)
		{
			graphic.size = { 100.0f, 100.0f };
			graphic.shapes.clear();

			VectorGraphic::Shape rim;
			AddCircle(rim.curves, { 50.0f, 50.0f }, 48.0f);
			rim.paint.color = { 0.72f, 0.45f, 0.04f, 1.0f };
			graphic.shapes.push_back(rim);

			/* Lit from the top left, the gradient transform maps the circle around (42, 38) to a radius of 1 */
			VectorGraphic::Shape face;
			AddCircle(face.curves, { 50.0f, 50.0f }, 40.0f);
			face.paint.type = VectorGraphic::PaintType::RadialGradient;
			face.paint.stops = { { 0.0f, { 1.0f, 0.95f, 0.6f, 1.0f } }, { 1.0f, { 0.95f, 0.66f, 0.1f, 1.0f } } };
			const float gradientRadius = 50.0f;
			face.paint.gradientTransform = glm::mat3(
				1.0f / gradientRadius, 0.0f, 0.0f,
				0.0f, 1.0f / gradientRadius, 0.0f,
				-42.0f / gradientRadius, -38.0f / gradientRadius, 1.0f);
			graphic.shapes.push_back(face);

			VectorGraphic::Shape ring;
			AddCircle(ring.curves, { 50.0f, 50.0f }, 27.0f);
			ring.paint.color = { 0.85f, 0.55f, 0.08f, 1.0f };
			ring.strokeWidth = 5.0f;
			graphic.shapes.push_back(ring);

			VectorGraphic::Shape shine;
			AddCircle(shine.curves, { 36.0f, 32.0f }, 6.0f);
			shine.paint.color = { 1.0f, 1.0f, 1.0f, 0.75f };
			graphic.shapes.push_back(shine);
		}

		void LoadFox()
		{
			foxSkeleton = new SkeletonData();
			foxMesh = new MeshData();
			int gltfId = GltfImporter::Load("assets/examples/Fox.glb");
			GltfImporter::GenerateSkeleton(gltfId, *foxSkeleton);
			GltfImporter::GenerateMeshData(gltfId, foxVertexLayout, *foxMesh);
			MeshProcessor::RemoveUnusedBones(*foxMesh, *foxSkeleton);

			/* Same import as thirdperson, facing -z and about 0.8 tall */
			Transform foxImportTransform;
			foxImportTransform.rotation = glm::quat(glm::vec3(0.0f, glm::radians(180.0f), 0.0f));
			foxImportTransform.scale = 0.01f;
			MeshProcessor::TransformMesh(*foxMesh, foxImportTransform);
			MeshProcessor::TransformSkeleton(*foxSkeleton, foxImportTransform);
			VoxelVolumeData foxVoxelVolume;
			foxVoxelVolume.BuildFromMesh(*foxMesh, 0.005f);
			MeshProcessor::ComputeVertexAmbientOcclusion(*foxMesh, &foxVoxelVolume);

			fox = scene.CreateEntity();
			fox.AddComponent<Transform>();
			SkinnedMesh& skinnedMesh = fox.AddComponent<SkinnedMesh>(foxMesh, foxSkeleton, &foxMaterial);
			skinnedMesh.uniformOverrides[0]["color"].p = &foxColor;

			foxWeights.resize(3);
			foxBlendSpace = foxSkeleton->AddNodeBlendSpace1D({ { "Survey", 1.0f, 0.0f }, { "Walk", 1.0f, 0.5f }, { "Run", 2.3f, 1.0f } }, 1.0f, foxWeights.data());
			foxSkeleton->SetAnimate(true);
		}

		Entity CreateText(const ScreenCoordinates& screenCoordinates, const char* string, float size, int alignmentH, int alignmentV)
		{
			Entity entity = scene.CreateEntity();
			entity.AddComponent<ScreenCoordinates>() = screenCoordinates;
			Text& text = entity.AddComponent<Text>(fontPath, string, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), size);
			text.alignmentH = alignmentH;
			text.alignmentV = alignmentV;
			text.outlineColor = { 0.1f, 0.08f, 0.05f, 1.0f };
			text.outlineWidth = 0.06f;
			return entity;
		}

		glm::vec3 GetRight(const glm::vec3& direction)
		{
			return glm::cross(direction, glm::vec3(0.0f, 1.0f, 0.0f));
		}

		glm::vec3 GetPathPosition(const Run& run, float s, float x, float y)
		{
			return run.start + run.direction * s + GetRight(run.direction) * x + glm::vec3(0.0f, y, 0.0f);
		}

		Entity AddPathMesh(Run& run, const MeshData& mesh, const glm::vec3& color, float s, float x, float y = 0.0f)
		{
			Entity entity = scene.CreateEntity();
			Transform& transform = entity.AddComponent<Transform>();
			transform.position = GetPathPosition(run, s, x, y);
			transform.rotation = glm::quatLookAt(run.direction, glm::vec3(0.0f, 1.0f, 0.0f));
			Mesh& meshComponent = entity.AddComponent<Mesh>(&mesh, &worldMaterial);
			meshComponent.uniformOverrides[0]["color"].p = &color;
			run.entities.push_back(entity);
			return entity;
		}

		void AddCoin(Run& run, float s, float x, float y)
		{
			Entity entity = scene.CreateEntity();
			entity.AddComponent<Transform>().position = GetPathPosition(run, s, x, y);
			entity.AddComponent<VectorBillboard>(&coinGraphic, COIN_SIZE);
			run.coins.push_back({ entity, s, x, y });
			run.entities.push_back(entity);
		}

		float GetLaneX(int lane)
		{
			return (float) lane * LANE_WIDTH;
		}

		Turn PickTurn()
		{
			/* Three turns the same way would bring the path back over itself */
			Turn turn = Random::Float() < 0.5f ? Turn::Left : Turn::Right;
			if (sameTurnCount >= 2 && turn == lastTurn)
				turn = turn == Turn::Left ? Turn::Right : Turn::Left;
			sameTurnCount = turn == lastTurn ? sameTurnCount + 1 : 1;
			lastTurn = turn;
			return turn;
		}

		void GenerateRun()
		{
			Run run;
			uint32_t tileCount;
			uint32_t firstObstacleTile;
			if (runs.empty())
			{
				run.start = glm::vec3(0.0f);
				run.direction = glm::vec3(0.0f, 0.0f, -1.0f);
				tileCount = FIRST_RUN_TILES;
				firstObstacleTile = 4;
			}
			else
			{
				const Run& previous = runs.back();
				glm::vec3 corner = previous.start + previous.direction * previous.cornerS;
				glm::vec3 previousRight = GetRight(previous.direction);
				run.direction = previous.turn == Turn::Left ? -previousRight : previousRight;
				run.start = corner + run.direction * (PATH_WIDTH * 0.5f);
				tileCount = MIN_RUN_TILES + Random::Int(MAX_RUN_TILES - MIN_RUN_TILES + 1);
				firstObstacleTile = 1;
			}
			run.turn = PickTurn();
			run.cornerS = (float) tileCount * TILE_LENGTH + PATH_WIDTH * 0.5f;

			bool previousTileHasObstacle = false;
			for (uint32_t i = 0; i < tileCount; i++)
			{
				float tileS = ((float) i + 0.5f) * TILE_LENGTH;
				const glm::vec3& stoneColor = stoneColors[i % 2];
				bool hasObstacle = i >= firstObstacleTile && i + 1 < tileCount && !previousTileHasObstacle && Random::Float() < OBSTACLE_CHANCE;
				previousTileHasObstacle = hasObstacle;
				ObstacleType type = (ObstacleType) Random::Int(4);

				if (hasObstacle && type == ObstacleType::Gap)
				{
					float edgeLength = (TILE_LENGTH - GAP_LENGTH) * 0.5f;
					AddPathMesh(run, tileEdgeMesh, stoneColor, tileS - TILE_LENGTH * 0.5f + edgeLength * 0.5f, 0.0f);
					AddPathMesh(run, tileEdgeMesh, stoneColor, tileS + TILE_LENGTH * 0.5f - edgeLength * 0.5f, 0.0f);
				}
				else
					AddPathMesh(run, tileMesh, stoneColor, tileS, 0.0f);

				/* Ruined pillars along both sides */
				if (i % 2 == 1)
					for (float side : { -1.0f, 1.0f })
						AddPathMesh(run, pillarMeshes[Random::Int(2)], pillarColor, tileS, side * (PATH_WIDTH * 0.5f + 0.7f));

				int coinLane = Random::Int(3) - 1;
				if (hasObstacle)
				{
					switch (type)
					{
					case ObstacleType::LowWall:
						AddPathMesh(run, lowWallMesh, lowWallColor, tileS, 0.0f);
						run.obstacles.push_back({ type, tileS, 0.2f, 0.0f });
						break;
					case ObstacleType::Bar:
						AddPathMesh(run, barMesh, barColor, tileS, 0.0f);
						run.obstacles.push_back({ type, tileS, 0.15f, 0.0f });
						break;
					case ObstacleType::Gap:
						run.obstacles.push_back({ type, tileS, GAP_LENGTH * 0.5f, 0.0f });
						break;
					case ObstacleType::Crate:
					{
						/* One or two lanes blocked, crates can also be jumped over */
						int freeLane = Random::Int(3) - 1;
						bool twoCrates = Random::Float() < 0.5f;
						for (int lane = -1; lane <= 1; lane++)
						{
							if (lane == freeLane || (!twoCrates && lane != (freeLane == 1 ? -1 : freeLane + 1)))
								continue;
							AddPathMesh(run, crateMesh, crateColor, tileS, GetLaneX(lane));
							run.obstacles.push_back({ type, tileS, CRATE_SIZE * 0.5f, GetLaneX(lane) });
						}
						coinLane = freeLane;
						break;
					}
					}
					/* Coins arc over what has to be jumped */
					if (type == ObstacleType::LowWall || type == ObstacleType::Gap)
						for (int c = -2; c <= 2; c++)
							AddCoin(run, tileS + (float) c * 0.9f, GetLaneX(coinLane), COIN_HEIGHT + 0.9f * glm::cos((float) c * 0.6f));
					else if (type == ObstacleType::Crate)
						for (int c = -1; c <= 1; c++)
							AddCoin(run, tileS + (float) c * 1.2f, GetLaneX(coinLane), COIN_HEIGHT);
				}
				else if (Random::Float() < 0.35f)
				{
					for (int c = -1; c <= 1; c++)
						AddCoin(run, tileS + (float) c * 1.2f, GetLaneX(coinLane), COIN_HEIGHT);
				}
			}

			/* The corner tile, with a wall where the path ends and a pillar on the outer side */
			AddPathMesh(run, cornerMesh, cornerColor, run.cornerS, 0.0f);
			AddPathMesh(run, endWallMesh, wallColor, run.cornerS + PATH_WIDTH * 0.5f + 0.3f, 0.0f);
			float outerSide = run.turn == Turn::Left ? 1.0f : -1.0f;
			AddPathMesh(run, pillarMeshes[1], pillarColor, run.cornerS, outerSide * (PATH_WIDTH * 0.5f + 0.7f));
			runs.push_back(std::move(run));
		}

		void DestroyRun(Run& run)
		{
			for (Entity entity : run.entities)
				scene.DestroyEntity(entity);
			run.entities.clear();
		}

		void Restart()
		{
			for (Run& run : runs)
				DestroyRun(run);
			runs.clear();
			currentRun = 0;
			lastTurn = Turn::Left;
			sameTurnCount = 0;
			for (uint32_t i = 0; i <= RUNS_AHEAD; i++)
				GenerateRun();

			state = State::Running;
			s = 1.0f;
			x = y = verticalSpeed = 0.0f;
			speed = START_SPEED;
			slideTimer = fallTimer = crouch = runTime = distance = 0.0f;
			coins = 0;
			targetLane = 0;
			grounded = true;
			turnQueued = false;
			foxRotation = glm::quatLookAt(runs[0].direction, glm::vec3(0.0f, 1.0f, 0.0f));
			cameraDirection = runs[0].direction;
			cameraPosition = GetPathPosition(runs[0], s - CAMERA_DISTANCE, 0.0f, CAMERA_HEIGHT);
			messageText.SetEnabled(false);
			hintText.SetEnabled(true);
		}

		bool IsOverFloor(const Run& run, float s, float x)
		{
			/* Negative s is still the previous run's corner tile */
			if (glm::abs(x) > PATH_WIDTH * 0.5f + 0.1f || s < -PATH_WIDTH || s > run.cornerS + PATH_WIDTH * 0.5f)
				return false;
			for (const Obstacle& obstacle : run.obstacles)
				if (obstacle.type == ObstacleType::Gap && glm::abs(s - obstacle.s) < obstacle.halfDepth - 0.25f)
					return false;
			return true;
		}

		bool HitsObstacle(const Run& run)
		{
			for (const Obstacle& obstacle : run.obstacles)
			{
				if (s + FOX_FRONT < obstacle.s - obstacle.halfDepth || s - FOX_BACK > obstacle.s + obstacle.halfDepth)
					continue;
				switch (obstacle.type)
				{
				case ObstacleType::LowWall:
					if (y < LOW_WALL_HEIGHT - 0.05f)
						return true;
					break;
				case ObstacleType::Bar:
					/* The fox only fits under it sliding on the ground */
					if (slideTimer <= 0.0f || y > 0.05f)
						return true;
					break;
				case ObstacleType::Crate:
					if (glm::abs(x - obstacle.x) < CRATE_SIZE * 0.5f + 0.15f && y < CRATE_SIZE - 0.1f)
						return true;
					break;
				case ObstacleType::Gap:
					break;
				}
			}
			return false;
		}

		/* Continues on the next run from the same world position, so nothing jumps */
		void TakeTurn()
		{
			const Run& run = runs[currentRun];
			const Run& next = runs[currentRun + 1];
			glm::vec3 position = GetPathPosition(run, s, x, 0.0f);
			s = glm::dot(position - next.start, next.direction);
			x = glm::dot(position - next.start, GetRight(next.direction));
			targetLane = glm::clamp((int) glm::round(x / LANE_WIDTH), -1, 1);
			turnQueued = false;
			currentRun++;

			/* Keep the run just left so it doesn't disappear in front of the camera */
			while (currentRun > 1)
			{
				DestroyRun(runs.front());
				runs.pop_front();
				currentRun--;
			}
			while (runs.size() - currentRun <= RUNS_AHEAD)
				GenerateRun();
		}

		void GameOver(const char* reason)
		{
			state = State::GameOver;
			gameOverTime = 0.0f;
			printf("[Fox Dash] %s after %u m with %u coins\n", reason, (uint32_t) distance, coins);
			sprintf(messageString, "%s\n%u points\nR or Enter to play again", reason, (uint32_t) distance + coins * COIN_VALUE);
			messageText.SetEnabled(true);
		}

		Controls ReadControls()
		{
			Controls controls;
			controls.left = Input::KeyDown(Input::KeyCode::Left) || Input::KeyDown(Input::KeyCode::A);
			controls.right = Input::KeyDown(Input::KeyCode::Right) || Input::KeyDown(Input::KeyCode::D);
			controls.jump = Input::KeyDown(Input::KeyCode::Up) || Input::KeyDown(Input::KeyCode::W) || Input::KeyDown(Input::KeyCode::Space);
			controls.slide = Input::KeyDown(Input::KeyCode::Down) || Input::KeyDown(Input::KeyCode::S);
			return controls;
		}

		/* Presses what a player would for the closest obstacles, distances are from the fox's nose to the obstacle's near side */
		Controls GetAutopilotControls()
		{
			Controls controls;
			const Run& run = runs[currentRun];
			if (!turnQueued && s > run.cornerS - 3.0f)
			{
				controls.left = run.turn == Turn::Left;
				controls.right = run.turn == Turn::Right;
				return controls;
			}

			int desiredLane = targetLane;
			for (const Obstacle& obstacle : run.obstacles)
			{
				float distanceAhead = obstacle.s - obstacle.halfDepth - (s + FOX_FRONT);
				if (distanceAhead < -obstacle.halfDepth * 2.0f || distanceAhead > speed * 0.7f)
					continue;
				switch (obstacle.type)
				{
				case ObstacleType::LowWall:
				case ObstacleType::Gap:
					controls.jump = grounded && distanceAhead < speed * 0.15f;
					break;
				case ObstacleType::Bar:
					controls.slide = grounded && slideTimer <= 0.0f && distanceAhead < speed * 0.08f;
					break;
				case ObstacleType::Crate:
				{
					/* Moves to the closest lane without a crate on this tile */
					bool laneBlocked[3] = { false, false, false };
					for (const Obstacle& other : run.obstacles)
						if (other.type == ObstacleType::Crate && other.s == obstacle.s)
							laneBlocked[(int) glm::round(other.x / LANE_WIDTH) + 1] = true;
					if (laneBlocked[targetLane + 1])
						for (int offset : { 1, -1, 2, -2 })
							if (targetLane + offset >= -1 && targetLane + offset <= 1 && !laneBlocked[targetLane + offset + 1])
							{
								desiredLane = targetLane + offset;
								break;
							}
					break;
				}
				}
			}
			controls.left = desiredLane < targetLane;
			controls.right = desiredLane > targetLane;
			return controls;
		}

		void UpdateRunner(float deltaTime)
		{
			Controls controls = autopilot ? GetAutopilotControls() : ReadControls();
			bool left = controls.left;
			bool right = controls.right;
			bool jump = controls.jump;
			bool slide = controls.slide;

			const Run& run = runs[currentRun];
			if (state == State::Running)
			{
				runTime += deltaTime;
				speed = glm::min(speed + ACCELERATION * deltaTime, MAX_SPEED);
				if (left || right)
				{
					Turn pressed = left ? Turn::Left : Turn::Right;
					if (s > run.cornerS - TURN_WINDOW && pressed == run.turn)
						turnQueued = true;
					else
						targetLane = glm::clamp(targetLane + (left ? -1 : 1), -1, 1);
				}
				if (jump && grounded)
				{
					verticalSpeed = JUMP_SPEED;
					slideTimer = 0.0f;
					grounded = false;
				}
				if (slide)
				{
					slideTimer = SLIDE_TIME;
					/* Sliding in the air drops back down quickly */
					if (!grounded)
						verticalSpeed = glm::min(verticalSpeed, -JUMP_SPEED * 1.5f);
				}
			}

			if (state != State::GameOver)
			{
				float forwardSpeed = state == State::Falling ? speed * 0.5f : speed;
				s += forwardSpeed * deltaTime;
				if (state == State::Running)
					distance += forwardSpeed * deltaTime;
				float laneOffset = GetLaneX(targetLane) - x;
				x += glm::clamp(laneOffset, -LANE_CHANGE_SPEED * deltaTime, LANE_CHANGE_SPEED * deltaTime);
				slideTimer = glm::max(slideTimer - deltaTime, 0.0f);

				verticalSpeed -= GRAVITY * deltaTime;
				y += verticalSpeed * deltaTime;
				bool overFloor = IsOverFloor(run, s, x);
				grounded = overFloor && y <= 0.0f && y > -0.3f;
				if (grounded)
				{
					y = 0.0f;
					verticalSpeed = 0.0f;
				}
				if (state == State::Running && !overFloor && y < -0.25f)
				{
					state = State::Falling;
					fallTimer = 0.0f;
				}
			}

			if (state == State::Running)
			{
				if (turnQueued && s >= run.cornerS)
					TakeTurn();
				else if (s + FOX_FRONT > run.cornerS + PATH_WIDTH * 0.5f)
					GameOver("Missed the turn!");
				else if (HitsObstacle(run))
					GameOver("Ouch!");
			}
			else if (state == State::Falling)
			{
				fallTimer += deltaTime;
				if (fallTimer > FALL_TIME)
					GameOver("You fell");
			}

			Run& currentRunData = runs[currentRun];
			for (Coin& coin : currentRunData.coins)
			{
				if (!coin.entity.IsEnabled())
					continue;
				if (state == State::Running && glm::abs(coin.s - s) < 0.7f && glm::abs(coin.x - x) < 0.6f && glm::abs(coin.y - (y + 0.4f)) < 0.7f)
				{
					coin.entity.SetEnabled(false);
					coins++;
					continue;
				}
				coin.entity.GetComponent<VectorBillboard>().size = COIN_SIZE * (1.0f + 0.08f * glm::sin(runTime * 6.0f + coin.s));
			}
		}

		void UpdateFox(float deltaTime)
		{
			const Run& run = runs[currentRun];
			crouch = glm::mix(crouch, slideTimer > 0.0f && grounded ? 1.0f : 0.0f, glm::min(deltaTime * 15.0f, 1.0f));
			/* Leans back going up and forward coming down or sliding */
			float pitch = grounded ? -0.25f * crouch : glm::clamp(verticalSpeed * 0.05f, -0.35f, 0.35f);
			glm::quat targetRotation = glm::quatLookAt(run.direction, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(pitch, glm::vec3(1.0f, 0.0f, 0.0f));
			foxRotation = glm::slerp(foxRotation, targetRotation, glm::min(deltaTime * 12.0f, 1.0f));

			Transform& transform = fox.GetComponent<Transform>();
			transform.position = GetPathPosition(run, s, x, y - FOX_SLIDE_DROP * crouch);
			transform.rotation = foxRotation;

			foxSkeleton->SetBlendSpace1DPosition(foxBlendSpace, state == State::GameOver ? 0.0f : 1.0f);
			foxSkeleton->UpdateAnimation(state == State::GameOver ? deltaTime : deltaTime * speed / START_SPEED);
		}

		void UpdateCamera(float deltaTime)
		{
			const Run& run = runs[currentRun];
			cameraDirection = glm::normalize(glm::mix(cameraDirection, run.direction, glm::min(deltaTime * 5.0f, 1.0f)));
			/* Stays at the path's height when the fox falls */
			glm::vec3 foxPosition = GetPathPosition(run, s, x, glm::max(y, 0.0f));
			glm::vec3 targetPosition = foxPosition - cameraDirection * CAMERA_DISTANCE + glm::vec3(0.0f, CAMERA_HEIGHT, 0.0f);
			cameraPosition = glm::mix(cameraPosition, targetPosition, glm::min(deltaTime * 8.0f, 1.0f));
			Transform& transform = cameraObject.GetComponent<Transform>();
			transform.position = cameraPosition;
			transform.LookAt(foxPosition + cameraDirection * 3.0f + glm::vec3(0.0f, 0.8f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

			/* The ground far below follows along so it never ends */
			ground.GetComponent<Transform>().position = glm::vec3(glm::round(foxPosition.x / 50.0f) * 50.0f, 0.0f, glm::round(foxPosition.z / 50.0f) * 50.0f);
		}
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.windowTitle = "Fox Dash";
		id.clearColor = { 0.62f, 0.78f, 0.92f };
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({
			"https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/Fox/glTF-Binary/Fox.glb",
			"http://fonts.gstatic.com/s/abeezee/v11/mE5BOuZKGln_Ex0uYKpIaw.ttf"
			}, "assets/examples/");

		worldMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		worldMaterial.fragShaderFilePath = "examples/templerun/world.frag";
		worldMaterial.uniforms["color"] = { DataType::vec3f32, nullptr };
		foxMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		foxMaterial.fragShaderFilePath = "examples/templerun/fox.frag";
		foxMaterial.uniforms["color"] = { DataType::vec3f32, nullptr };

		CreateMeshes();
		CreateCoinGraphic(coinGraphic);
		LoadFox();

		ground = scene.CreateEntity();
		ground.AddComponent<Transform>();
		ground.AddComponent<Mesh>(&groundMesh, &worldMaterial).uniformOverrides[0]["color"].p = &groundColor;

		cameraObject = scene.CreateEntity();
		cameraObject.AddComponent<Transform>();
		Camera& camera = cameraObject.AddComponent<Camera>();
		camera.fieldOfView = glm::radians(70.0f);
		camera.farClippingPlane = 400.0f;

		scoreText = CreateText({ { 0.0f, 0.0f }, { 24, 40 } }, scoreString, 36.0f, ALIGNMENT_LEFT, ALIGNMENT_TOP);
		messageText = CreateText({ { 0.5f, 0.4f }, { 0, 0 } }, messageString, 56.0f, ALIGNMENT_CENTER, ALIGNMENT_CENTER);
		hintText = CreateText({ { 0.5f, 1.0f }, { 0, -30 } },
			"Left/Right: change lane, or turn at corners\nUp/Space: jump    Down: slide",
			28.0f, ALIGNMENT_CENTER, ALIGNMENT_BOTTOM);

		for (int i = 1; i < argc; i++)
			if (std::string(argv[i]) == "--autopilot")
				autopilot = true;

		Restart();
	}

	void Game::Terminate()
	{
		for (Run& run : runs)
			Game::DestroyRun(run);
		runs.clear();
		scene.DestroyEntity(fox);
		scene.DestroyEntity(cameraObject);
		scene.DestroyEntity(ground);
		scene.DestroyEntity(scoreText);
		scene.DestroyEntity(messageText);
		scene.DestroyEntity(hintText);
		for (MeshData* mesh : { &tileMesh, &tileEdgeMesh, &cornerMesh, &endWallMesh, &lowWallMesh, &barMesh, &crateMesh, &pillarMeshes[0], &pillarMeshes[1], &groundMesh })
			mesh->Destroy();
		foxMesh->Destroy();
		delete foxMesh;
		delete foxSkeleton;
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		if (state == State::GameOver)
		{
			gameOverTime += deltaTime;
			/* The autopilot plays again by itself, like an attract mode */
			if (Input::KeyDown(Input::KeyCode::R) || Input::KeyDown(Input::KeyCode::Enter) || (autopilot && gameOverTime > 2.5f))
				Restart();
		}

		UpdateRunner(deltaTime);
		UpdateFox(deltaTime);
		UpdateCamera(deltaTime);

		sprintf(scoreString, "%u m   %u coins", (uint32_t) distance, coins);
		if (runTime > 6.0f)
			hintText.SetEnabled(false);
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Fox Dash"))
			{
				if (ImGui::MenuItem("Restart", "R"))
					Restart();
				ImGui::MenuItem("Autopilot", nullptr, &autopilot);
				ImGui::TextUnformatted("Left/Right or A/D: change lane, or turn near a corner");
				ImGui::TextUnformatted("Up, W or Space: jump");
				ImGui::TextUnformatted("Down or S: slide");
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
	}
}
