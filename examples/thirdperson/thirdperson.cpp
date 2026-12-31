#include <GLFW/glfw3.h>
#include <imgui.h>
#include <iostream>
#include <fstream>
#include <cstring>
#include <random>

#include <glm/gtx/rotate_vector.hpp>

#include <Defaults.h>
#include <Game.h>
#include <Math.hpp>
#include <Input.h>
#include <FileUtils.h>
#include <Random.h>
#include <EntityIntersect.h>
#include <Network.h>

#include <Renderer/Renderer.h>

#include <Importer/GltfImporter.h>
#include <Importer/ObjImporter.h>
#include <Importer/SvgImporter.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>


#include <Components/Mesh.h>
#include <Components/Camera.h>
#include <Components/Transform.h>
#include <Components/Collider.h>
#include <Components/ScreenCoordinates.h>
#include <Components/VectorImage.h>

#include "../Terrain.hpp"

#define MOUSE_SENSITIVITY 0.003
#define SCROLL_SENSITIVITY 0.12

#define GIMBAL_ROTATION_SPEED 15.0f
#define MODEL_OFFSET 50.0
#define MIN_CAMERA_DISTANCE 0.5f

#define GIMBAL_OFFSET_SHANYUNG 1.0f
#define GIMBAL_OFFSET_FOX 0.5f

#define TREE_COUNT 500
#define MAX_CHARACTER_CONTACTS 12
#define CHARACTER_COLLISION_PASSES 3
#define CHARACTER_PUSH_ITERATIONS 8
#define CHARACTER_MAX_STEP 0.15f
#define SHANYUNG_FALL_SPEED 1.5f // vertical speed after which the fall animation plays, so small drops don't trigger it
#define SHANYUNG_SLOPE_RANGE 45.0f // ground angle in degrees at the edge of the blend space, steeper is clamped to it

#define MAX_SHOT_DISTANCE 150.0f
#define FIRE_INTERVAL 0.11f
#define RECOIL_PUSHBACK 0.05f
#define RECOIL_KICK 0.07f
#define RECOIL_RECOVERY 12.0f
#define MAX_RECOIL 1.6f
#define CAMERA_KICK 0.006f
#define TRACER_LIFETIME 0.06f
#define CROSSHAIR_SCALE 0.10f

/* Every instance on the local network sees every other one. A new player broadcasts a join packet on DISCOVERY_PORT,
then all players send their state every frame to every player they know about. A state packet from an unknown player
also adds it, that's how a new player learns about the ones that were already there. Packets are sent as raw memory,
and the world is only the same everywhere because buildings and trees are placed with a fixed seed. Random's numbers
depend on the standard library, so all instances must run on the same platform */
#define DISCOVERY_PORT 40100
#define JOIN_SEND_COUNT 3 // UDP can lose packets
#define JOIN_SEND_INTERVAL 0.3f
#define PLAYER_TIMEOUT 3.0f
#define REMOTE_SMOOTHING 15.0f
#define PACKET_MAGIC 0x53465450 // "SFTP"

#include "houseObjectManager.h"

namespace sf
{
	namespace Game
	{
		Scene scene;
		Entity gimbal, cameraObject;
		Entity shanyung, fox, foxCol;

		std::vector<Entity> houseObjects;

		struct BitmapAoData
		{
			glm::vec3 origin;
			glm::vec3 size;
		};
		MeshData* buildingMeshes[3];
		MeshData* buildingColMeshes[3];
		Bitmap buildingAoBitmaps[3];
		/* Where the walls are, with voxels thinner than them. building.frag uses it to keep its AO samples out of the walls */
		Bitmap buildingSolidBitmaps[3];
		BitmapAoData buildingAoData[3];
		const std::vector<const char*> buildingMeshNames = {"ba2f", "ba3f", "house"};
		std::vector<const std::vector<ObjImporter::ObjMarkerExt>*> perBuildingMarkers;
		std::vector<LODGroup*> buildingLodGroups;
		uint32_t houseCountPerGroup[] = { 4, 6, 8 };
		struct BuildingData
		{
			Entity entity;
			uint32_t type;
		};
		std::vector<BuildingData> houses;

		std::vector<Entity> treeLeavesColliders;
		std::vector<Entity> trees;
		/* Static colliders found by the last collision grid query */
		std::vector<Entity> nearbyColliders;
		glm::vec3 targetGimbalRotation;

		float cameraDistance;

		Buffer::Layout positionOnlyVertexLayout = Buffer::Layout({
			Buffer::Component::Position
		});

		Buffer::Layout treeObjectVertexLayout = Buffer::Layout({
			Buffer::Component::Position,
			Buffer::Component::Normal,
			Buffer::Component::UV,
			Buffer::Component::AO
		});

		Buffer::Layout houseObjectVertexLayout = Buffer::Layout({
			Buffer::Component::Position,
			Buffer::Component::Normal,
			Buffer::Component::UV
		});

		Buffer::Layout characterVertexLayout = Buffer::Layout({
			Buffer::Component::BoneIndices,
			Buffer::Component::BoneWeights,
			Buffer::Component::Position,
			Buffer::Component::UV,
			Buffer::Component::AO
		});
		SkeletonData* shanyungSkeleton;
		MeshData* shanyungMesh;
		uint32_t shanyungBlendSpace;
		uint32_t shanyungCrouchBlendSpace;
		uint32_t shanyungRifleBlendSpace;
		uint32_t shanyungRifleCrouchBlendSpace;
		uint32_t shanyungFall;
		glm::vec2 shanyungBlendSpaceCurrentPos;
		glm::vec2 shanyungRifleBlendSpaceCurrentPos;
		std::vector<float> shanyungWeights;
		std::vector<float> shanyungCrouchWeights;
		std::vector<float> shanyungRifleWeights;
		std::vector<float> shanyungRifleCrouchWeights;
		std::vector<float> shanyungSpeedPerAnimation;
		std::vector<glm::vec2> shanyungRifleSpeedPerAnimation;
		float shanyungVerticalSpeed = 0.0f;
		float shanyungCapsuleSeparation;
		LODGroup shanyungLodGroup;
		bool shanyungIsAiming = false;
		bool forceAim = false;
		bool showMuzzle = false;
		float shanyungAimingWeight = 0.0f;
		bool shanyungIsCrouching = false;
		float shanyungCrouchWeight = 0.0f;
		float shanyungFallingWeight = 0.0f;
		glm::vec3 shanyungAimCameraPosition;

		Entity gun, crosshair;
		MeshData* gunMesh;
		VectorGraphic crosshairGraphic;
		const glm::vec3 gunColors[3] = { { 0.05f, 0.05f, 0.055f }, { 0.12f, 0.12f, 0.12f }, { 0.25f, 0.25f, 0.26f } };
		uint32_t shanyungSpineBones[3];
		uint32_t shanyungChestBone;
		uint32_t shanyungRightHandBone;
		uint32_t shanyungLeftHandBone;
		// Kept out of the skeleton so UpdateAnimation doesn't solve them, they are solved after placing the gun.
		// The animation already puts the right hand where it should be, it only needs IK to follow the recoil
		std::unordered_map<uint32_t, TwoBoneIkData> shanyungLeftArmIk;
		std::unordered_map<uint32_t, TwoBoneIkData> shanyungBothArmsIk;
		glm::vec3 rightHandIkPos, leftHandIkPos;
		glm::quat rightHandIkRot, leftHandIkRot;
		// The gun mesh has the right wrist at the origin and the barrel along +Z
		glm::vec3 gunMuzzle = { 0.0f, 0.068f, 0.7f };
		glm::vec3 leftHandPosInGun = { 0.052f, 0.051f, 0.340f };
		glm::vec3 rightHandOffsetInGun = glm::vec3(0.0f); // moves the right hand away from where the animation puts it
		bool overrideRightHandOffset = false; // set from ImGui, otherwise it's interpolated from the captured offsets
		Transform gunInHandOffset = { { 0.026f, 0.01f, 0.0f } }; // moves the gun away from the right hand
		glm::vec3 gunInHandEuler = glm::vec3(0.0f), gunBackEuler = { 125.254f, -83.847f, -32.491f }; // degrees, edited from ImGui
		glm::quat leftHandRotInGun;
		Transform gunBackOffset = { {0.422f, 2.294f, -0.978f}, glm::quat(glm::radians(gunBackEuler)), 1.0f }; // relative to the chest bone
		float gunRecoil = 0.0f;
		float gunFireCooldown = 0.0f;
		struct Tracer
		{
			glm::vec3 from, to;
			float life;
		};
		std::vector<Tracer> tracers;
		// const glm::vec3 shanyungAimLeftHandOffset = { 0.052f, 0.051f, 0.340f };
		// const glm::vec3 shanyungAimGunOffset = { 0.026f, 0.01f, 0.0f };
		const glm::vec3 shanyungAimCrouchRightHandOffset = { -0.066f, -0.058f, -0.116f };
		const glm::vec3 shanyungAimCrouchMovingRightHandOffset = { -0.030f, 0.020f, -0.064f };
		const glm::vec3 shanyungAimStandRightHandOffset = { 0.074f, 0.178f, 0.016f };
		const glm::vec3 shanyungAimStandMovingRightHandOffset = { -0.030f, 0.058f, -0.01f };

		SkeletonData* foxSkeleton;
		MeshData* foxMesh;
		uint32_t foxBlendSpace;
		float foxBlendSpaceCurrentPos;
		std::vector<float> foxWeights;
		std::vector<float> foxSpeedPerAnimation;
		float foxVerticalSpeed = 0.0f;
		float foxSphereSeparation;

		Material buildingMaterial;
		Material buildingObjectMaterial;
		Material buildingFlatMaterial;
		Material characterMaterial;
		Material genericMaterial;
		Material treeLeavesMaterial;
		Terrain terrain;

		const glm::vec3 treeBranchColor = { 128.0f / 255.0f, 96.0f / 255.0f, 89.0f / 255.0f };
		const glm::vec3 skinColor = { 0.82f, 0.66f, 0.52f };
		const glm::vec3 eyeColor = { 1.0f, 1.0f, 1.0f };
		const glm::vec3 foxColor = { 213.0f / 255.0f, 119.0f / 255.0f, 5.0f / 255.0f };

		LODSpec houseLodSpec;
		LODSpec shanyungLodSpec;

		Bitmap eyeColorBitmap;
		Bitmap euroAshBranchBitmap;
		Bitmap euroAshLeafBitmap;

		enum class PacketType : uint32_t { Join, State, Leave };
		struct PacketHeader
		{
			uint32_t magic;
			PacketType type;
			uint32_t playerId;
		};
		struct StatePacket
		{
			PacketHeader header;
			uint32_t sequence;
			glm::vec3 position;
			glm::quat rotation;
		};
		struct RemotePlayer
		{
			uint32_t id;
			Network::Address address;
			Entity entity;
			SkeletonData* skeleton;
			uint32_t blendSpace;
			float blendSpacePos;
			Transform target;
			uint32_t lastSequence;
			float timeSinceLastPacket;
		};
		// Copied before any animation node is added, each remote player gets its own copy so it animates on its own
		SkeletonData shanyungSkeletonTemplate;
		std::vector<RemotePlayer> remotePlayers;
		Network::UdpSocket gameSocket, discoverySocket;
		uint32_t localPlayerId;
		uint32_t joinPacketsLeft = JOIN_SEND_COUNT;
		float joinSendTimer = 0.0f;
		uint32_t nextSequence = 0;

		void UpdateCamera(float deltaTime, Entity targetCharacter, float gimbalOffsetY)
		{
			Transform& gimbalT = gimbal.GetComponent<Transform>();
			Transform& camT = cameraObject.GetComponent<Transform>();

			cameraDistance -= glm::sqrt(cameraDistance) * (Input::Key(Input::KeyCode::LeftShift) ? 0.5f : 1.0f) * (Input::MouseScrollUp() ? SCROLL_SENSITIVITY : 0.0f);
			cameraDistance += glm::sqrt(cameraDistance) * (Input::Key(Input::KeyCode::LeftShift) ? 0.5f : 1.0f) * (Input::MouseScrollDown() ? SCROLL_SENSITIVITY : 0.0f);
			cameraDistance = glm::max(MIN_CAMERA_DISTANCE, cameraDistance);

			gimbalT.position = targetCharacter.GetComponent<Transform>().position + glm::vec3(0.0f, gimbalOffsetY, 0.0f);
			if (!Input::IsCursorEnabled())
			{
				targetGimbalRotation.y -= Input::MousePosDeltaX() * MOUSE_SENSITIVITY;
				targetGimbalRotation.x += Input::MousePosDeltaY() * MOUSE_SENSITIVITY;
			}
			targetGimbalRotation.x = glm::clamp(targetGimbalRotation.x, -Math::Pi * 0.499f, Math::Pi * 0.499f);

			gimbalT.rotation = glm::slerp(gimbalT.rotation, glm::quat(targetGimbalRotation), deltaTime * GIMBAL_ROTATION_SPEED);

			camT.position = gimbalT.position + gimbalT.Forward() * cameraDistance;

			Geometry::RayHit rh;
			for (uint32_t i = 0; i < houses.size(); i++)
			{
				if (EntityIntersect::MovingSphereMesh(gimbal, camT.position - gimbalT.position, houses[i].entity, &rh))
					camT.position = gimbalT.position + gimbalT.Forward() * rh.distance;
			}
			/* Hills between the character and the camera */
			if (terrain.MovingSphereCast(EntityIntersect::GetWorldSphere(gimbal), camT.position - gimbalT.position, &rh))
				camT.position = gimbalT.position + gimbalT.Forward() * rh.distance;

			camT.LookAt(gimbalT.position, glm::vec3(0.0, 1.0, 0.0));
			float terrainY;
			terrain.Sample(camT.position, terrainY);
			camT.position.y = glm::max(camT.position.y, terrainY);

			if (shanyung.IsEnabled())
			{
				glm::vec3 noAimPos = camT.position;
				camT.position = glm::mix(noAimPos, shanyungAimCameraPosition, shanyungAimingWeight);
			}
		}

		void SwitchCharacter()
		{
			bool f = fox.IsEnabled();
			fox.SetEnabled(!f);
			foxCol.SetEnabled(!f);
			shanyung.SetEnabled(f);
			gun.SetEnabled(f);
			crosshair.SetEnabled(false);
		}

		uint32_t FindBone(const SkeletonData& skeleton, const char* name)
		{
			for (uint32_t i = 0; i < skeleton.GetBoneCount(); i++)
				if (skeleton.GetBoneData(i).name != nullptr && strcmp(skeleton.GetBoneData(i).name, name) == 0)
					return i;
			assert(false);
			return ~0u;
		}

		// Distance from the camera to whatever is under the crosshair
		float AimRaycast(const glm::vec3& origin, const glm::vec3& dir)
		{
			float hitDistance = MAX_SHOT_DISTANCE;
			Geometry::RayHit rh;
			scene.QueryStaticColliders(origin, dir, hitDistance, nearbyColliders);
			for (Entity other : nearbyColliders)
			{
				/* Only houses, which have mesh colliders */
				if (other.GetComponent<Collider>().mode == CollisionMode::Mesh && EntityIntersect::RayMesh(origin, dir, other, &rh) && rh.distance < hitDistance)
					hitDistance = rh.distance;
			}
			if (terrain.RayCast(origin, dir, &rh, hitDistance))
				hitDistance = rh.distance;
			return hitDistance;
		}

		/* Runs after the animation and camera updates.
		While aiming, the spine bends towards the aim pitch and the gun goes in the animated right hand pointing at the crosshair target,
		then the left hand is solved onto the gun with the two bone IK. Recoil moves the gun and the right hand is solved to follow it */
		void UpdateShanyungGun(float deltaTime)
		{
			Transform& e_t = shanyung.GetComponent<Transform>();
			const Transform& camT = cameraObject.GetComponent<Transform>();
			SkeletonCoreData& core = shanyungSkeleton->core;
			float w = shanyungAimingWeight;

			if (!overrideRightHandOffset)
			{
				float movingWeight = glm::min(glm::length(shanyungRifleBlendSpaceCurrentPos), 1.0f);
				glm::vec3 stand = glm::mix(shanyungAimStandRightHandOffset, shanyungAimStandMovingRightHandOffset, movingWeight);
				glm::vec3 crouch = glm::mix(shanyungAimCrouchRightHandOffset, shanyungAimCrouchMovingRightHandOffset, movingWeight);
				rightHandOffsetInGun = glm::mix(stand, crouch, shanyungCrouchWeight);
			}

			glm::vec3 aimTarget = camT.position + camT.Forward() * AimRaycast(camT.position, camT.Forward());
			glm::vec3 aimTargetEntitySpace = e_t.Inverse().ApplyToPoint(aimTarget);

			bool fired = false;
			gunFireCooldown -= deltaTime;
			if (shanyungIsAiming && w > 0.9f && Input::MouseButton(0) && !ImGui::GetIO().WantCaptureMouse && gunFireCooldown <= 0.0f)
			{
				gunFireCooldown = FIRE_INTERVAL;
				gunRecoil = glm::min(gunRecoil + 1.0f, MAX_RECOIL);
				targetGimbalRotation.x -= CAMERA_KICK;
				fired = true;
			}
			gunRecoil *= glm::exp(-deltaTime * RECOIL_RECOVERY);

			Transform gunEntitySpace;
			if (w > 0.01f)
			{
				// The character faces +Z, so aiming up is a negative rotation around X
				glm::vec3 aimDir = glm::normalize(aimTargetEntitySpace - core.boneTransforms[shanyungRightHandBone].position);
				float pitch = glm::clamp(glm::asin(glm::clamp(aimDir.y, -1.0f, 1.0f)), glm::radians(-70.0f), glm::radians(70.0f));
				for (uint32_t i = 0; i < 3; i++)
				{
					glm::quat boneRot = core.boneTransforms[shanyungSpineBones[i]].rotation;
					glm::quat pitchRot = glm::angleAxis(-pitch * w / 3.0f, glm::vec3(1.0f, 0.0f, 0.0f));
					core.boneLocalTransforms[shanyungSpineBones[i]].rotation *= glm::inverse(boneRot) * pitchRot * boneRot;
				}
				core.PropagateLocalTransforms();

				const Transform& rightHand = core.boneTransforms[shanyungRightHandBone];
				const Transform& leftHand = core.boneTransforms[shanyungLeftHandBone];
				aimDir = glm::normalize(aimTargetEntitySpace - rightHand.position);
				glm::quat aimRot = glm::quatLookAt(-aimDir, glm::vec3(0.0f, 1.0f, 0.0f));
				glm::vec3 grip = rightHand.position + aimRot * rightHandOffsetInGun * w;
				aimDir = glm::normalize(aimTargetEntitySpace - grip);
				aimRot = glm::quatLookAt(-aimDir, glm::vec3(0.0f, 1.0f, 0.0f));
				glm::quat recoilKick = glm::angleAxis(-gunRecoil * RECOIL_KICK * w, aimRot * glm::vec3(1.0f, 0.0f, 0.0f));
				Transform handAimed;
				handAimed.rotation = recoilKick * aimRot;
				handAimed.position = grip - aimDir * gunRecoil * RECOIL_PUSHBACK * w;
				Transform gunAimed = handAimed;
				gunAimed.Apply(gunInHandOffset);

				// Solving the right arm onto its own position would be degenerate, so it is only solved while it has to move
				bool recoiling = gunRecoil > 0.01f || glm::dot(rightHandOffsetInGun, rightHandOffsetInGun) > 1e-8f;
				rightHandIkPos = handAimed.position;
				rightHandIkRot = recoilKick * rightHand.rotation;
				leftHandIkPos = glm::mix(leftHand.position, gunAimed.ApplyToPoint(leftHandPosInGun), w);
				leftHandIkRot = glm::slerp(leftHand.rotation, gunAimed.rotation * leftHandRotInGun, w);
				core.PropagateLocalTransforms(recoiling ? &shanyungBothArmsIk : &shanyungLeftArmIk, true);

				if (w > 0.5f)
					gunEntitySpace = gunAimed;
			}
			if (w <= 0.5f)
			{
				gunEntitySpace = core.boneTransforms[shanyungChestBone];
				gunEntitySpace.Apply(gunBackOffset);
				gunEntitySpace.scale = 1.0f;
			}

			Transform& gunT = gun.GetComponent<Transform>();
			gunT = e_t;
			gunT.Apply(gunEntitySpace);

			/* Same building or terrain AO as Shanyung, set in CharacterStepCastShanyung */
			std::unordered_map<std::string, UniformData>& shanyungOverrides = shanyung.GetComponent<SkinnedMesh>().uniformOverrides[0];
			for (std::unordered_map<std::string, UniformData>& gunOverrides : gun.GetComponent<Mesh>().uniformOverrides)
				for (const char* name : { "useAoSampler", "useTerrainAo", "aoSampler", "aoSamplerOrigin", "aoSamplerSize", "aoSamplerModelPosition", "aoSamplerModelRotation" })
					gunOverrides[name] = shanyungOverrides[name];

			if (fired)
				tracers.push_back({ gunT.ApplyToPoint(gunMuzzle), aimTarget, TRACER_LIFETIME });
			if (showMuzzle)
			{
				Sphere muzzleMarker;
				muzzleMarker.center = gunT.ApplyToPoint(gunMuzzle);
				muzzleMarker.radius = 0.03f;
				Renderer::Debug::AddSphere(muzzleMarker, glm::vec3(1.0f, 0.0f, 0.0f));
			}

			crosshair.SetEnabled(w > 0.9f);
			crosshair.GetComponent<VectorImage>().scale = CROSSHAIR_SCALE * (1.0f + 0.35f * gunRecoil);
		}

		float CharacterStepCastShanyung(Entity charEntity)
		{
			Transform& test_t = charEntity.GetComponent<Transform>();
			Capsule cc_world = charEntity.GetComponent<Collider>().data.capsule.ApplyTransform(test_t);

			bool hitMesh = false;
			int hitMeshIndex;
			Geometry::RayHit rh;
			for (int i = 0; i < houses.size(); i++)
			{
				if (EntityIntersect::MovingCapsuleMesh(charEntity, glm::vec3(0.0f, -30.0f, 0.0f), houses[i].entity, &rh))
				{
					hitMesh = true;
					hitMeshIndex = i;
					break;
				}
			}
			glm::vec3 capsuleBottom = cc_world.centerA - glm::vec3(0.0f, cc_world.radius, 0.0f);
			float terrainY;
			terrain.Sample(capsuleBottom, terrainY);
			float terrainDis = capsuleBottom.y - terrainY;
			if (hitMesh)
			{
				Transform& buildingTransform = houses[hitMeshIndex].entity.GetComponent<Transform>();
				SkinnedMesh& sm = shanyung.GetComponent<SkinnedMesh>();
				sm.uniformOverrides[0]["useAoSampler"].u32 = sm.uniformOverrides[1]["useAoSampler"].u32 = 1;
				sm.uniformOverrides[0]["useTerrainAo"].u32 = sm.uniformOverrides[1]["useTerrainAo"].u32 = 0;
				sm.uniformOverrides[0]["aoSampler"].p = sm.uniformOverrides[1]["aoSampler"].p = &buildingAoBitmaps[houses[hitMeshIndex].type];
				sm.uniformOverrides[0]["aoSamplerOrigin"].p = sm.uniformOverrides[1]["aoSamplerOrigin"].p = &buildingAoData[houses[hitMeshIndex].type].origin;
				sm.uniformOverrides[0]["aoSamplerSize"].p = sm.uniformOverrides[1]["aoSamplerSize"].p = &buildingAoData[houses[hitMeshIndex].type].size;
				sm.uniformOverrides[0]["aoSamplerModelPosition"].p = sm.uniformOverrides[1]["aoSamplerModelPosition"].p = &buildingTransform.position;
				sm.uniformOverrides[0]["aoSamplerModelRotation"].p = sm.uniformOverrides[1]["aoSamplerModelRotation"].p = &buildingTransform.rotation;
				return glm::min(terrainDis, rh.distance);
			}
			else
			{
				SkinnedMesh& sm = shanyung.GetComponent<SkinnedMesh>();
				sm.uniformOverrides[0]["useAoSampler"].u32 = sm.uniformOverrides[1]["useAoSampler"].u32 = 0;
				sm.uniformOverrides[0]["useTerrainAo"].u32 = sm.uniformOverrides[1]["useTerrainAo"].u32 = 1;
				return terrainDis;
			}
		}

		float CharacterStepCastFox(Entity charEntity)
		{
			bool hitMesh = false;
			int hitMeshIndex;
			Geometry::RayHit rh;
			for (int i = 0; i < houses.size(); i++)
			{
				if (EntityIntersect::MovingSphereMesh(charEntity, glm::vec3(0.0f, -30.0f, 0.0f), houses[i].entity, &rh))
				{
					hitMesh = true;
					hitMeshIndex = i;
					break;
				}
			}
			Sphere sc_world = charEntity.GetComponent<Collider>().data.sphere.ApplyTransform(charEntity.GetComponent<Transform>());
			glm::vec3 sphereBottom = sc_world.center - glm::vec3(0.0f, sc_world.radius, 0.0f);
			float terrainY;
			terrain.Sample(sphereBottom, terrainY);
			float terrainDis = sphereBottom.y - terrainY;
			if (hitMesh)
			{
				Transform& buildingTransform = houses[hitMeshIndex].entity.GetComponent<Transform>();
				SkinnedMesh& sm = fox.GetComponent<SkinnedMesh>();
				sm.uniformOverrides[0]["useAoSampler"].u32 = 1;
				sm.uniformOverrides[0]["useTerrainAo"].u32 = 0;
				sm.uniformOverrides[0]["aoSampler"].p = &buildingAoBitmaps[houses[hitMeshIndex].type];
				sm.uniformOverrides[0]["aoSamplerOrigin"].p = &buildingAoData[houses[hitMeshIndex].type].origin;
				sm.uniformOverrides[0]["aoSamplerSize"].p = &buildingAoData[houses[hitMeshIndex].type].size;
				sm.uniformOverrides[0]["aoSamplerModelPosition"].p = &buildingTransform.position;
				sm.uniformOverrides[0]["aoSamplerModelRotation"].p = &buildingTransform.rotation;
				return glm::min(terrainDis, rh.distance);
			}
			else
			{
				SkinnedMesh& sm = fox.GetComponent<SkinnedMesh>();
				sm.uniformOverrides[0]["useAoSampler"].u32 = 0;
				sm.uniformOverrides[0]["useTerrainAo"].u32 = 1;
				return terrainDis;
			}
		}

		/* Moves the character collider by disp and pushes it out horizontally of the static colliders it ends up in.
		disp is split in steps no longer than CHARACTER_MAX_STEP so it doesn't go through thin walls when running.
		Returns whether it moved into a wall, walls are the houses, which have mesh colliders */
		bool MoveCharacter(Entity character, const glm::vec3& disp)
		{
			Transform& t = character.GetComponent<Transform>();
			bool movedIntoWall = false;
			uint32_t stepCount = glm::max(1u, (uint32_t)glm::ceil(glm::length(disp) / CHARACTER_MAX_STEP));
			for (uint32_t step = 0; step < stepCount; step++)
			{
				t.position += disp / (float)stepCount;
				/* Pushing out of one collider can push into another one, so test again after each push */
				for (int pass = 0; pass < CHARACTER_COLLISION_PASSES; pass++)
				{
					/* Contacts with every nearby collider go in contacts, each test gets the space left */
					uint32_t contactCount = 0;
					Geometry::ContactData contacts[MAX_CHARACTER_CONTACTS];
					bool contactIsWall[MAX_CHARACTER_CONTACTS];
					scene.QueryStaticColliders(EntityIntersect::GetWorldBounds(character), nearbyColliders);
					for (Entity other : nearbyColliders)
					{
						if (contactCount == MAX_CHARACTER_CONTACTS)
							break;
						uint32_t otherCount;
						if (EntityIntersect::Intersect(character, other, MAX_CHARACTER_CONTACTS - contactCount, &otherCount, contacts + contactCount))
						{
							bool isWall = other.GetComponent<Collider>().mode == CollisionMode::Mesh;
							for (uint32_t i = 0; i < otherCount; i++)
								contactIsWall[contactCount + i] = isWall;
							contactCount += otherCount;
						}
					}

					/* Each contact asks for the horizontal part of normal * depth along its flat normal, a wall's whole depth */
					glm::vec3 pushNormals[MAX_CHARACTER_CONTACTS];
					float pushDepths[MAX_CHARACTER_CONTACTS];
					uint32_t pushCount = 0;
					for (uint32_t i = 0; i < contactCount; i++)
					{
						glm::vec3 flatCharacterNormal = glm::normalize(glm::vec3(contacts[i].normalA.x, 0.0f, contacts[i].normalA.z));
						glm::vec3 flatOtherNormal = glm::normalize(glm::vec3(contacts[i].normalB.x, 0.0f, contacts[i].normalB.z));

						if (pass == 0)
						{
							Renderer::Debug::AddLine(t.position + glm::vec3(0.0f, 0.3f, 0.0f), t.position + glm::vec3(0.0f, 0.3f, 0.0f) + flatOtherNormal, glm::vec3(0.0f, 0.0f, 1.0f));
							Renderer::Debug::AddLine(t.position + glm::vec3(0.0f, 0.4f, 0.0f), t.position + glm::vec3(0.0f, 0.4f, 0.0f) + flatCharacterNormal, glm::vec3(1.0f, 0.0f, 0.0f));
						}
						/* Also false for floors, their flat normals are NaN */
						if (glm::dot(flatCharacterNormal, flatOtherNormal) < -0.777f)
						{
							if (contactIsWall[i] && glm::dot(disp, flatOtherNormal) < 0.0f)
								movedIntoWall = true;
							pushNormals[pushCount] = flatOtherNormal;
							pushDepths[pushCount] = contacts[i].depth * glm::length(glm::vec2(contacts[i].normalB.x, contacts[i].normalB.z));
							pushCount++;
						}
					}

					/* Solved together, moving by the average of what the contacts still miss each iteration. Contacts
					facing the same way push once, two meeting at a corner push out of both, and two facing each other
					settle in the middle */
					glm::vec3 push(0.0f);
					for (int iteration = 0; iteration < CHARACTER_PUSH_ITERATIONS; iteration++)
					{
						glm::vec3 correction(0.0f);
						uint32_t missingCount = 0;
						for (uint32_t i = 0; i < pushCount; i++)
						{
							float missing = pushDepths[i] - glm::dot(push, pushNormals[i]);
							if (missing > 0.0f)
							{
								correction += pushNormals[i] * missing;
								missingCount++;
							}
						}
						if (missingCount == 0)
							break;
						push += correction / (float)missingCount;
					}
					if (glm::length2(push) < 1e-10f)
						break;
					t.position += push;
				}
			}
			return movedIntoWall;
		}

		int FindRemotePlayer(uint32_t id)
		{
			for (int i = 0; i < remotePlayers.size(); i++)
				if (remotePlayers[i].id == id)
					return i;
			return -1;
		}

		RemotePlayer& AddRemotePlayer(uint32_t id, const Network::Address& address)
		{
			printf("Player %08x joined from %s\n", id, address.ToString().c_str());
			remotePlayers.emplace_back();
			RemotePlayer& rp = remotePlayers.back();
			rp.id = id;
			rp.address = address;
			rp.lastSequence = 0;
			rp.timeSinceLastPacket = 0.0f;
			rp.blendSpacePos = 0.0f;

			// Only the walk and run animations, the speed comes from how fast the received position moves
			rp.skeleton = new SkeletonData(shanyungSkeletonTemplate);
			rp.blendSpace = rp.skeleton->AddNodeBlendSpace2D(
				{
					{ "idleShort", 1.0f, { 0.0f, 0.0f } },
					{ "walk", 1.0f, { 0.5f, 0.0f } },
					{ "run", 1.0f, { 1.0f, 0.0f } },
				},
				{ 0.0f, 0.0f });
			rp.skeleton->SetAnimate(true);

			rp.entity = scene.CreateEntity();
			rp.entity.AddComponent<Transform>();
			SkinnedMesh& sm = rp.entity.AddComponent<SkinnedMesh>(&shanyungLodGroup, rp.skeleton, &genericMaterial);
			sm.uniformOverrides[1]["color"].p = &skinColor;
			sm.uniformOverrides[0]["useColorSampler"].u32 = 1;
			sm.uniformOverrides[0]["colorSampler"].p = &eyeColorBitmap;
			rp.entity.SetEnabled(false); // until its first state arrives
			return rp;
		}

		void RemoveRemotePlayer(int index)
		{
			printf("Player %08x left\n", remotePlayers[index].id);
			scene.DestroyEntity(remotePlayers[index].entity);
			delete remotePlayers[index].skeleton;
			remotePlayers.erase(remotePlayers.begin() + index);
		}

		void SendToAllPlayers(const void* data, uint32_t size)
		{
			for (const RemotePlayer& rp : remotePlayers)
				gameSocket.Send(rp.address, data, size);
		}

		void UpdateNetwork(float deltaTime)
		{
			if (!gameSocket.IsOpen())
				return;

			joinSendTimer -= deltaTime;
			if (joinPacketsLeft > 0 && joinSendTimer <= 0.0f)
			{
				PacketHeader join = { PACKET_MAGIC, PacketType::Join, localPlayerId };
				gameSocket.Send(Network::Address::Broadcast(DISCOVERY_PORT), &join, sizeof(join));
				joinPacketsLeft--;
				joinSendTimer = JOIN_SEND_INTERVAL;
			}

			uint8_t buffer[256];
			Network::Address from;
			int received;
			// The join packet comes from the sender's game socket, so its address is where to send the state to
			while ((received = discoverySocket.Receive(from, buffer, sizeof(buffer))) >= 0)
			{
				const PacketHeader* header = (const PacketHeader*)buffer;
				if (received < sizeof(PacketHeader) || header->magic != PACKET_MAGIC || header->type != PacketType::Join || header->playerId == localPlayerId)
					continue;
				if (FindRemotePlayer(header->playerId) == -1)
					AddRemotePlayer(header->playerId, from);
			}
			while ((received = gameSocket.Receive(from, buffer, sizeof(buffer))) >= 0)
			{
				const PacketHeader* header = (const PacketHeader*)buffer;
				if (received < sizeof(PacketHeader) || header->magic != PACKET_MAGIC || header->playerId == localPlayerId)
					continue;
				int index = FindRemotePlayer(header->playerId);
				if (header->type == PacketType::Leave)
				{
					if (index != -1)
						RemoveRemotePlayer(index);
				}
				else if (header->type == PacketType::State && received == sizeof(StatePacket))
				{
					const StatePacket* state = (const StatePacket*)buffer;
					RemotePlayer& rp = index == -1 ? AddRemotePlayer(header->playerId, from) : remotePlayers[index];
					rp.timeSinceLastPacket = 0.0f;
					// Late packets would move the character back
					if (rp.entity.IsEnabled() && (int32_t)(state->sequence - rp.lastSequence) <= 0)
						continue;
					rp.lastSequence = state->sequence;
					rp.target.position = state->position;
					rp.target.rotation = state->rotation;
					if (!rp.entity.IsEnabled())
					{
						rp.entity.GetComponent<Transform>() = rp.target;
						rp.entity.SetEnabled(true);
					}
				}
			}

			StatePacket state;
			state.header = { PACKET_MAGIC, PacketType::State, localPlayerId };
			state.sequence = ++nextSequence;
			state.position = shanyung.GetComponent<Transform>().position;
			state.rotation = shanyung.GetComponent<Transform>().rotation;
			SendToAllPlayers(&state, sizeof(state));

			for (int i = (int)remotePlayers.size() - 1; i >= 0; i--)
			{
				RemotePlayer& rp = remotePlayers[i];
				rp.timeSinceLastPacket += deltaTime;
				if (rp.timeSinceLastPacket > PLAYER_TIMEOUT)
				{
					RemoveRemotePlayer(i);
					continue;
				}
				if (!rp.entity.IsEnabled())
					continue;

				Transform& t = rp.entity.GetComponent<Transform>();
				glm::vec3 previousPosition = t.position;
				float smoothing = glm::min(1.0f, deltaTime * REMOTE_SMOOTHING);
				t.position = glm::mix(t.position, rp.target.position, smoothing);
				t.rotation = glm::slerp(t.rotation, rp.target.rotation, smoothing);

				// Walk at shanyungSpeedPerAnimation[1] and run at [2], same as the local character
				float speed = deltaTime > 0.0f ? glm::length(glm::vec2(t.position.x - previousPosition.x, t.position.z - previousPosition.z)) / deltaTime : 0.0f;
				float targetBlendSpacePos = speed < shanyungSpeedPerAnimation[1] ?
					0.5f * speed / shanyungSpeedPerAnimation[1] :
					glm::min(1.0f, 0.5f + 0.5f * (speed - shanyungSpeedPerAnimation[1]) / (shanyungSpeedPerAnimation[2] - shanyungSpeedPerAnimation[1]));
				rp.blendSpacePos = glm::mix(rp.blendSpacePos, targetBlendSpacePos, glm::min(1.0f, deltaTime * 7.0f));
				rp.skeleton->SetBlendSpace2DPosition(rp.blendSpace, { rp.blendSpacePos, 0.0f });
				rp.skeleton->UpdateAnimation(deltaTime);
			}
		}
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.cursorRequired = false;
		id.toolBarEnabled = false;
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({
			"https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/master/2.0/Fox/glTF-Binary/Fox.glb",
			"https://us.v-cdn.net/5021068/uploads/editor/ha/7frj09nru4zu.png",
			"https://github.com/santaclose/sample_models/raw/master/shanyung_blendspace2d.glb",
			"https://casual-effects.com/g3d/data10/research/model/horseChestnut/chestnut.zip",
			"https://opengameart.org/sites/default/files/ultimate_gun_pack_by_quaternius.zip"
			}, "assets/examples/");

		eyeColorBitmap.CreateFromFile("assets/examples/eye_c.png");
		euroAshLeafBitmap.CreateFromFile("assets/examples/rb3d/AshFoliage_diffuse.png");
		/* Matches the alpha threshold in tree.frag so distant leaves don't thin out */
		euroAshLeafBitmap.alphaCoverageThreshold = 0.8f;

		characterMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		characterMaterial.fragShaderFilePath = "examples/thirdperson/buildingObject.frag";
		characterMaterial.uniforms["useAoSampler"] = { DataType::b, 0 };
		characterMaterial.uniforms["aoSampler"] = { DataType::bitmap, nullptr };
		characterMaterial.uniforms["aoSamplerOrigin"] = { DataType::vec3f32, nullptr };
		characterMaterial.uniforms["aoSamplerSize"] = { DataType::vec3f32, nullptr };
		characterMaterial.uniforms["aoSamplerModelPosition"] = { DataType::vec3f32, nullptr };
		characterMaterial.uniforms["aoSamplerModelRotation"] = { DataType::vec4f32, nullptr };

		buildingFlatMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		buildingFlatMaterial.fragShaderFilePath = "assets/shaders/defaultFlat.frag";

		genericMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		genericMaterial.fragShaderFilePath = "examples/thirdperson/generic.frag";
		genericMaterial.uniforms["color"] = { DataType::vec3f32, nullptr };
		genericMaterial.uniforms["useColorSampler"] = { DataType::b, 0 };
		genericMaterial.uniforms["colorSampler"] = { DataType::bitmap, nullptr };
		genericMaterial.uniforms["useAoSampler"] = { DataType::b, 0 };
		genericMaterial.uniforms["aoSampler"] = { DataType::bitmap, nullptr };
		genericMaterial.uniforms["aoSamplerOrigin"] = { DataType::vec3f32, nullptr };
		genericMaterial.uniforms["aoSamplerSize"] = { DataType::vec3f32, nullptr };
		genericMaterial.uniforms["aoSamplerModelPosition"] = { DataType::vec3f32, nullptr };
		genericMaterial.uniforms["aoSamplerModelRotation"] = { DataType::vec4f32, nullptr };
		/* Turned on for the characters when they're not on a building, set after the terrain is created */
		genericMaterial.uniforms["useTerrainAo"] = { DataType::b, 0 };
		genericMaterial.uniforms["terrainAoSampler"] = { DataType::bitmap, nullptr };
		genericMaterial.uniforms["terrainAoOrigin"] = { DataType::vec3f32, nullptr };
		genericMaterial.uniforms["terrainAoPixelSize"] = { DataType::f32, 0 };
		genericMaterial.uniforms["terrainAoResolution"] = { DataType::f32, 0 };

		treeLeavesMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		treeLeavesMaterial.fragShaderFilePath = "examples/thirdperson/tree.frag";
		treeLeavesMaterial.uniforms["texSampler"] = { DataType::bitmap, &euroAshLeafBitmap };
		treeLeavesMaterial.usesAlphaToCoverage = true;
		treeLeavesMaterial.isDoubleSided = true;

		buildingMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		buildingMaterial.fragShaderFilePath = "examples/thirdperson/building.frag";
		buildingMaterial.uniforms["aoSampler"] = { DataType::bitmap, nullptr };
		buildingMaterial.uniforms["solidSampler"] = { DataType::bitmap, nullptr };
		buildingMaterial.uniforms["aoSamplerOrigin"] = { DataType::vec3f32, nullptr };
		buildingMaterial.uniforms["aoSamplerSize"] = { DataType::vec3f32, nullptr };
		buildingMaterial.uniforms["aoSamplerModelPosition"] = { DataType::vec3f32, nullptr };
		buildingMaterial.uniforms["aoSamplerModelRotation"] = { DataType::vec4f32, nullptr };

		buildingObjectMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		buildingObjectMaterial.fragShaderFilePath = "examples/thirdperson/buildingObject.frag";
		buildingObjectMaterial.uniforms["aoSampler"] = { DataType::bitmap, nullptr };
		buildingObjectMaterial.uniforms["aoSamplerOrigin"] = { DataType::vec3f32, nullptr };
		buildingObjectMaterial.uniforms["aoSamplerSize"] = { DataType::vec3f32, nullptr };
		buildingObjectMaterial.uniforms["aoSamplerModelPosition"] = { DataType::vec3f32, nullptr };
		buildingObjectMaterial.uniforms["aoSamplerModelRotation"] = { DataType::vec4f32, nullptr };

		targetGimbalRotation = glm::vec3(0.0, glm::radians(180.0f), 0.0);
		cameraDistance = 3.0;
		shanyungRifleBlendSpaceCurrentPos = { 0.0f, 0.0f };
		shanyungBlendSpaceCurrentPos = { 0.0f, 0.0f };
		foxBlendSpaceCurrentPos = 0.0f;

		gimbal = scene.CreateEntity();
		cameraObject = scene.CreateEntity();

		gimbal.AddComponent<Transform>();
		Collider& c_col = gimbal.AddComponent<Collider>();
		c_col.mode = CollisionMode::Sphere;
		c_col.data.sphere = Sphere();
		c_col.data.sphere.radius = 0.15;

		Camera& cam = cameraObject.AddComponent<Camera>();
		cameraObject.AddComponent<Transform>();

		const char* terrainHeightmapFilePath = "/mnt/hgst/game_assets/wm_terrain_1025.r16";
		const uint32_t terrainResolution = 1025;
		const float terrainPixelSize = 0.5566f;
		terrain.Create(scene, terrainHeightmapFilePath, terrainPixelSize, 152.0f, 41,
			glm::vec3(-(float)(terrainResolution - 1) * 0.5f * terrainPixelSize, 0.0f, (float)(terrainResolution - 1) * 0.5f * terrainPixelSize));
		assert(terrain.heightmapResolution == terrainResolution);
		genericMaterial.uniforms["terrainAoSampler"].data.p = &terrain.aoBitmap;
		genericMaterial.uniforms["terrainAoOrigin"].data.p = &terrain.origin;
		genericMaterial.uniforms["terrainAoPixelSize"].data.f32 = terrain.heightmapPixelSize;
		genericMaterial.uniforms["terrainAoResolution"].data.f32 = (float) terrain.heightmapResolution;
		/* R flat ground low, G flat ground high, B cliff, A hydraulic sediment */
		terrain.SetLayers("/mnt/hgst/game_assets/wm_terrain_1025_splat.png", {
			{ "/mnt/hgst/game_assets/textures/sandstone_cracks/sandstone_cracks_diff_1k_reduced_contrast.jpg", 4.0f },
			{ "/mnt/hgst/game_assets/textures/sand/TexturesCom_DesertSand2_3x3_1K_albedo.png", 3.0f },
			{ "/mnt/hgst/game_assets/textures/rock_04/rock_04_diff_1k.jpg", 4.0f },
			{ "/mnt/hgst/game_assets/textures/sand/TexturesCom_DesertSand2_3x3_1K_albedo_brighter.png", 3.0f },
		});

		Renderer::SetEnvironment("/mnt/hgst/game_assets/overcast_soil_puresky_4k.hdr");

		hom::Initialize(treeObjectVertexLayout);

		// Houses
		printf("Loading buildings\n");
		{
			bool loadSucceeded = houseLodSpec.LoadFromFile("assets/examples/building.lod");
			assert(loadSucceeded);
			for (int i = 0; i < buildingMeshNames.size(); i++)
			{
				const char* name = buildingMeshNames[i];
				std::string filePath = std::string("assets/examples/") + std::string(name) + std::string(".obj");
				std::string colFilePath = std::string("assets/examples/") + std::string(name) + std::string("Col.obj");
				buildingMeshes[i] = new MeshData();
				int objid = ObjImporter::Load(filePath.c_str());
				ObjImporter::GenerateMeshData(objid, treeObjectVertexLayout, *buildingMeshes[i]);

				sf::VoxelVolumeData vv2;
				vv2.BuildFromMesh(*buildingMeshes[i], 0.12, 0u, 2);
				vv2.FillInsideOfMesh(*buildingMeshes[i]);
				std::string aoBitmapFileName = std::string("assets/examples/") + std::string(name) + std::string(".bitmap");
				if (!buildingAoBitmaps[i].LoadFromFile(aoBitmapFileName.c_str()))
				{
					sf::AmbientOcclusion::AmbientOcclusionBitmapFromVoxelVolume(vv2, buildingAoBitmaps[i]);
					buildingAoBitmaps[i].SaveToFile(aoBitmapFileName.c_str());
				}

				vv2.InsideOfMeshToBitmap(*buildingMeshes[i], 2, buildingSolidBitmaps[i]);

				buildingAoData[i].origin = vv2.offset;
				buildingAoData[i].size = glm::vec3((float) vv2.voxelCountPerAxis.x * vv2.voxelSize, (float) vv2.voxelCountPerAxis.y * vv2.voxelSize, (float) vv2.voxelCountPerAxis.z * vv2.voxelSize);

				buildingLodGroups.emplace_back();
				buildingLodGroups.back() = new LODGroup();
				buildingLodGroups.back()->Create(*buildingMeshes[i], houseLodSpec);

				perBuildingMarkers.emplace_back();
				perBuildingMarkers.back() = ObjImporter::GetMarkers(objid);
				printf("BUILDING WITH NAME %s has %u markers\n", name, perBuildingMarkers.back()->size());

				buildingColMeshes[i] = new MeshData();
				objid = ObjImporter::Load(colFilePath.c_str());
				ObjImporter::GenerateMeshData(objid, positionOnlyVertexLayout, *buildingColMeshes[i]);
			}

			printf("Placing buildings\n");
			/* Baking AO above uses up random numbers, without this the buildings and trees would move when a cache is missing
			and the terrain's cached AO wouldn't match them */
			Random::SetSeed(1);
			uint32_t attempts = 0;
			while (attempts < 5000)
			{
				int buildingToUseIndex = Random::Int(3);
				LODGroup* buildingLODGroup = buildingLodGroups[buildingToUseIndex];
				MeshData* buildingColMesh = buildingColMeshes[buildingToUseIndex];

				int numberOfBuildings = houseCountPerGroup[Random::Int(sizeof(houseCountPerGroup) / sizeof(houseCountPerGroup[0]))];
				houses.emplace_back();
				houses.back().type = buildingToUseIndex;
				houses.back().entity = scene.CreateEntity();
				Collider& houseCollider = houses.back().entity.AddComponent<Collider>();
				houseCollider.mode = CollisionMode::Mesh;
				houseCollider.data.meshData = buildingColMesh;
				float houseBoundingSphereRadius = buildingColMesh->GetBoundingSphere().radius;

				glm::vec2 area;
				uint32_t numStepsX;
				switch (numberOfBuildings)
				{
				case 4:
					area.x = houseBoundingSphereRadius * 2.0f * 2.0f;
					area.y = houseBoundingSphereRadius * 2.0f * 2.0f;
					numStepsX = 2;
					break;
				case 6:
					area.x = houseBoundingSphereRadius * 2.0f * 3.0f;
					area.y = houseBoundingSphereRadius * 2.0f * 2.0f;
					numStepsX = 3;
					break;
				case 8:
					area.x = houseBoundingSphereRadius * 2.0f * 4.0f;
					area.y = houseBoundingSphereRadius * 2.0f * 2.0f;
					numStepsX = 4;
					break;
				default:
					assert(false);
					break;
				}

				bool areaIsAvailable = true;
				glm::vec2 areaCenter;
				areaCenter.x = (Random::Float() - 0.5f) * ((float) terrainResolution) * 0.5f;
				areaCenter.y = (Random::Float() - 0.5f) * ((float) terrainResolution) * 0.5f;
				const float maxDeltaY = 0.02f;
				float areaRotation = Random::Float() * 2 * glm::pi<float>();
				uint32_t areaSampleCount = 1000;
				for ( ; areaSampleCount > 0; areaSampleCount--)
				{
					glm::vec2 right = glm::rotate(glm::vec2(area.x / 2.0f, 0.0f), areaRotation) * ((Random::Float() - 0.5f) * 2.0f);
					glm::vec2 forward = glm::rotate(glm::vec2(0.0f, area.y / 2.0f), areaRotation) * ((Random::Float() - 0.5f) * 2.0f);
					glm::vec3 sample = glm::vec3(areaCenter.x, 0.0f, areaCenter.y) + glm::vec3(right.x, 0.0f, right.y) + glm::vec3(forward.x, 0.0f, forward.y);
					for (int i = 0; i < houses.size() - 1; i++) // -1 because we added one to check the bounding sphere
					{
						Sphere houseSphere = houses[i].entity.GetComponent<Collider>().data.meshData->GetBoundingSphere().ApplyTransform(houses[i].entity.GetComponent<Transform>());
						if (glm::distance2(glm::vec2(sample.x, sample.z), glm::vec2(houseSphere.center.x, houseSphere.center.z)) < houseSphere.radius * houseSphere.radius)
						{
							areaIsAvailable = false;
							break;
						}
					}
					if (!areaIsAvailable)
						break;
					terrain.Sample(sample, sample.y);
					glm::vec3 sampleX = sample + glm::vec3(0.1f, 0.0f, 0.0f);
					terrain.Sample(sampleX, sampleX.y);
					glm::vec3 sampleZ = sample + glm::vec3(0.0f, 0.0f, 0.1f);
					terrain.Sample(sampleZ, sampleZ.y);
					if (glm::abs(sampleX.y - sample.y) > maxDeltaY || glm::abs(sampleZ.y - sample.y) > maxDeltaY)
					{
						areaIsAvailable = false;
						break;
					}
				}
				if (!areaIsAvailable)
				{
					attempts++;
					scene.DestroyEntity(houses.back().entity);
					houses.resize(houses.size() - 1);
				}
				else
				{
					attempts = 0;
					houses.resize(houses.size() + numberOfBuildings - 1);
					for (int i = 0; i < numberOfBuildings -1; i++)
					{
						houses[houses.size() - 1 - i].entity = scene.CreateEntity();
						Collider& groupHouseCollider = houses[houses.size() - 1 - i].entity.AddComponent<Collider>();
						groupHouseCollider.mode = CollisionMode::Mesh;
						groupHouseCollider.data.meshData = buildingColMesh;
						houses[houses.size() - 1 - i].type = buildingToUseIndex;
					}
					glm::vec2 right = glm::rotate(glm::vec2(1.0f, 0.0f), areaRotation);
					glm::vec2 forward = glm::rotate(glm::vec2(0.0f, 1.0f), areaRotation);
					glm::vec2 origin = areaCenter - right * area.x * 0.5f - forward * area.y * 0.5f;

					for (int i = 0; i < numberOfBuildings; i++)
					{
						glm::vec2 cursor = origin + right * (houseBoundingSphereRadius * (1 + 2 * (i % numStepsX))) + forward * (houseBoundingSphereRadius * (1 + 2 * (i / numStepsX)));
						Mesh& m = houses[houses.size() - 1 - i].entity.AddComponent<Mesh>(buildingLODGroup, &buildingMaterial);
						Transform& t = houses[houses.size() - 1 - i].entity.AddComponent<Transform>();
						t.position = glm::vec3(cursor.x, 0.0f, cursor.y);
						t.rotation = glm::quat(glm::vec3(0.0f, -areaRotation, 0.0f));
						terrain.Sample(t.position, t.position.y);
						houses[houses.size() - 1 - i].entity.MakeStatic();
						for (std::unordered_map<std::string, UniformData>& pieceOverrides : m.uniformOverrides)
						{
							pieceOverrides["aoSampler"].p = &buildingAoBitmaps[buildingToUseIndex];
							pieceOverrides["solidSampler"].p = &buildingSolidBitmaps[buildingToUseIndex];
							pieceOverrides["aoSamplerOrigin"].p = &buildingAoData[buildingToUseIndex].origin;
							pieceOverrides["aoSamplerSize"].p = &buildingAoData[buildingToUseIndex].size;
							pieceOverrides["aoSamplerModelPosition"].p = &t.position;
							pieceOverrides["aoSamplerModelRotation"].p = &t.rotation;
						}

						const std::vector<ObjImporter::ObjMarkerExt>* markers = perBuildingMarkers[buildingToUseIndex];
						for (const ObjImporter::ObjMarkerExt& marker : *markers)
						{
							houseObjects.emplace_back();
							houseObjects.back() = scene.CreateEntity();

							Transform& ho_t = houseObjects.back().AddComponent<Transform>();
							ho_t = t;
							Transform toApply;
							toApply.position = marker.position;
							toApply.rotation = marker.rotation;
							ho_t.Apply(toApply);
							const LODGroup* ho_lods = hom::GetLodsByType(marker.name);
							Mesh& ho_m = houseObjects.back().AddComponent<Mesh>(ho_lods, &buildingObjectMaterial);
							ho_m.uniformOverrides[0]["aoSampler"].p = &buildingAoBitmaps[buildingToUseIndex];
							ho_m.uniformOverrides[0]["aoSamplerOrigin"].p = &buildingAoData[buildingToUseIndex].origin;
							ho_m.uniformOverrides[0]["aoSamplerSize"].p = &buildingAoData[buildingToUseIndex].size;
							ho_m.uniformOverrides[0]["aoSamplerModelPosition"].p = &t.position;
							ho_m.uniformOverrides[0]["aoSamplerModelRotation"].p = &t.rotation;
							Collider& ho_col = houseObjects.back().AddComponent<Collider>();
							ho_col.mode = CollisionMode::MeshBoundingAAB;
							ho_col.data.meshData = ho_lods->sourceMesh;
							houseObjects.back().MakeStatic();
						}
					}
				}
			}

			printf("Placing trees\n");
			trees.reserve(TREE_COUNT);
			treeLeavesColliders.reserve(TREE_COUNT);
			for (int i = 0; i < TREE_COUNT; i++)
			{
				trees.emplace_back();
				trees.back() = scene.CreateEntity();
				const LODGroup* treeLodGroup = hom::GetLodsByType("tree");
				Mesh& m = trees.back().AddComponent<Mesh>(treeLodGroup, &genericMaterial);
				assert(m.uniformOverrides.size() == 2);
				m.uniformOverrides[0]["color"].p = &treeBranchColor;
				m.materials[1] = &treeLeavesMaterial;
				Collider& treeCollider = trees.back().AddComponent<Collider>();
				treeCollider.mode = CollisionMode::MeshBoundingSphere;
				treeCollider.data.meshData = &treeLodGroup->GetMeshDataForLOD(0);
				Transform& t = trees.back().AddComponent<Transform>();

				bool treeIsInAvailablePlace;
				do
				{
					treeIsInAvailablePlace = true;
					glm::vec2 treeCenter;
					treeCenter.x = (Random::Float() - 0.5f) * ((float) terrainResolution) * 0.5f;
					treeCenter.y = (Random::Float() - 0.5f) * ((float) terrainResolution) * 0.5f;
					t.position = glm::vec3(treeCenter.x, 0.0f, treeCenter.y);
					terrain.Sample(t.position, t.position.y);
					glm::vec3 sampleX = t.position + glm::vec3(0.1f, 0.0f, 0.0f);
					terrain.Sample(sampleX, sampleX.y);
					glm::vec3 sampleZ = t.position + glm::vec3(0.0f, 0.0f, 0.1f);
					terrain.Sample(sampleZ, sampleZ.y);
					float maxDeltaY = 0.02f;
					if (glm::abs(sampleX.y - t.position.y) > maxDeltaY || glm::abs(sampleZ.y - t.position.y) > maxDeltaY)
					{
						treeIsInAvailablePlace = false;
						continue;
					}
					t.rotation = glm::quat(glm::vec3(0.0f, Math::Pi * 2.0f * Random::Float(), 0.0f));
					t.scale = 0.75 * (Random::Float() + 1.0);

					scene.QueryStaticColliders(EntityIntersect::GetWorldBounds(trees.back()), nearbyColliders);
					for (Entity other : nearbyColliders)
					{
						/* Only houses, which have mesh colliders */
						if (other.GetComponent<Collider>().mode == CollisionMode::Mesh && EntityIntersect::Intersect(other, trees.back()))
							treeIsInAvailablePlace = false;
					}
				}
				while (!treeIsInAvailablePlace);
				treeCollider.mode = CollisionMode::Capsule;
				treeCollider.data.capsule = Capsule();
				treeCollider.data.capsule.centerA = glm::vec3(0.0f, 0.0f, 0.0f);
				treeCollider.data.capsule.centerB = glm::vec3(0.0f, 2.0f, 0.0f);
				treeCollider.data.capsule.radius = 0.2f * t.scale;
				trees.back().MakeStatic();
				treeLeavesColliders.emplace_back();
				treeLeavesColliders.back() = scene.CreateEntity();
				Transform& tt = treeLeavesColliders.back().AddComponent<Transform>();
				tt = t;
				Collider& treeLeavesCol = treeLeavesColliders.back().AddComponent<Collider>();
				treeLeavesCol.mode = CollisionMode::Sphere;
				treeLeavesCol.data.sphere.center = glm::vec3(0.0f, 12.0f, 0.0f);
				treeLeavesCol.data.sphere.radius = 5.75f;
				treeLeavesColliders.back().MakeStatic();
			}
		}

		/* After placing everything static, its colliders occlude the terrain. Delete the file to bake it again
		after changing what's placed on the terrain */
		printf("Baking terrain ambient occlusion\n");
		{
			/* One cache per heightmap, named after its file */
			std::string heightmapName = FileUtils::RemoveExtension(FileUtils::FileNameFromPath(terrainHeightmapFilePath));
			std::string terrainAoFileName = "assets/examples/terrainAo_" + heightmapName + ".bitmap";
			/* Loaded into another bitmap so the terrain's white one is kept for baking if there's no file */
			Bitmap cachedTerrainAo;
			if (cachedTerrainAo.LoadFromFile(terrainAoFileName.c_str()) &&
				cachedTerrainAo.width == terrain.aoBitmap.width && cachedTerrainAo.height == terrain.aoBitmap.height)
			{
				terrain.aoBitmap.Destroy();
				terrain.aoBitmap = cachedTerrainAo;
			}
			else
			{
				/* A cache baked for another size */
				cachedTerrainAo.Destroy();
				terrain.BakeAmbientOcclusion(scene);
				terrain.aoBitmap.SaveToFile(terrainAoFileName.c_str());
			}
		}

		printf("Creating characters\n");
		{
			shanyung = scene.CreateEntity();
			shanyung.AddComponent<Transform>();

			shanyungSkeleton = new SkeletonData();
			shanyungMesh = new MeshData();
			int gltfid = GltfImporter::Load("/home/san/claude/shanyungAnimF.glb");
			GltfImporter::GenerateSkinnedMeshData(gltfid, characterVertexLayout, *shanyungMesh, *shanyungSkeleton);
			shanyungSkeletonTemplate = *shanyungSkeleton;
			{
				sf::VoxelVolumeData shyvv;
				shyvv.BuildFromMesh(*shanyungMesh, 0.005);
				sf::AmbientOcclusion::ComputeVertexAmbientOcclusion(*shanyungMesh, &shyvv);
			}


			bool loadSucceeded = shanyungLodSpec.LoadFromFile("assets/examples/shanyung.lod");
			assert(loadSucceeded);
			shanyungLodGroup.Create(*shanyungMesh, shanyungLodSpec);
			SkinnedMesh& sm = shanyung.AddComponent<SkinnedMesh>(&shanyungLodGroup, shanyungSkeleton, &genericMaterial);
			assert(sm.uniformOverrides.size() == 2);
			sm.uniformOverrides[1]["color"].p = &skinColor;
			sm.uniformOverrides[0]["useColorSampler"].u32 = 1;
			sm.uniformOverrides[0]["colorSampler"].p = &eyeColorBitmap;

			Collider& e_col = shanyung.AddComponent<Collider>();
			e_col.mode = CollisionMode::Capsule;
			e_col.data.capsule = Capsule();
			Capsule& e_cc = e_col.data.capsule;
			e_cc.radius = 0.3;
			e_cc.centerA = glm::vec3(0.0f, 0.7f, 0.0f);
			e_cc.centerB = glm::vec3(0.0f, 1.2f, 0.0f);
			shanyungCapsuleSeparation = e_cc.centerA.y - e_cc.radius;

			/* Horizontal speeds measured from how fast the planted feet slide back, so they don't slip.
			The slope clips are stairs, made symmetric and retimed to a constant speed in this glb.
			Y is the average ground angle of their stairs, measured from where consecutive footprints land, over SHANYUNG_SLOPE_RANGE */
			shanyungSpeedPerAnimation = { 0.0f, 1.58f, 5.43f, 0.36f, 0.94f, 0.34f, 0.68f };
			shanyungWeights.resize(shanyungSpeedPerAnimation.size());
			shanyungBlendSpace = shanyungSkeleton->AddNodeBlendSpace2D(
				{
					{ "idleShort", 1.0f, { 0.0f, 0.0f } },
					{ "walk", 1.0f, { 0.5f, 0.0f } },
					{ "run", 1.0f, { 1.0f, 0.0f } },
					{ "walkUp", 1.0f, { 0.5f, 43.5f / SHANYUNG_SLOPE_RANGE } },
					{ "runUp", 1.0f, { 1.0f, 36.0f / SHANYUNG_SLOPE_RANGE } },
					{ "walkDown", 1.0f, { 0.5f, -33.0f / SHANYUNG_SLOPE_RANGE } },
					{ "runDown", 1.0f, { 1.0f, -28.0f / SHANYUNG_SLOPE_RANGE } },
				},
				{ 0.0f, 0.0f },
				shanyungWeights.data());
			const float base = 1.85f;
			const float diag = glm::cos(glm::radians(45.0f)) * base;
			shanyungRifleSpeedPerAnimation = { {0.0f, 0.0f}, {0.0f, base}, {-base, 0.0f}, {base, 0.0f}, {0.0f, -base}, {-diag, diag}, {diag, diag}, {-diag, -diag}, {diag, -diag} };
			shanyungRifleWeights.resize(shanyungRifleSpeedPerAnimation.size());
			shanyungRifleCrouchWeights.resize(shanyungRifleSpeedPerAnimation.size());
			shanyungRifleBlendSpace = shanyungSkeleton->AddNodeBlendSpace2D(
				{
					{"rifleIdle", 1.0f, {0.0f, 0.0f}},
					{"rifleForward", 1.0f, {0.0f, 1.0f}},
					{"rifleLeft", 1.0f, {-1.0f, 0.0f}},
					{"rifleRight", 1.0f, {1.0f, 0.0f}},
					{"rifleBackward", 1.0f, {0.0f, -1.0f}},
					{"rifleForwardLeft", 1.0f, {-1.0f, 1.0f}},
					{"rifleForwardRight", 1.0f, {1.0f, 1.0f}},
					{"rifleBackwardLeft", 1.0f, {-1.0f, -1.0f}},
					{"rifleBackwardRight", 1.0f, {1.0f, -1.0f}}
				},
				{ 0.0f, 0.0f },
				shanyungRifleWeights.data());
			shanyungRifleCrouchBlendSpace = shanyungSkeleton->AddNodeBlendSpace2D(
				{
					{"rifleCrouchIdle", 1.0f, {0.0f, 0.0f}},
					{"rifleCrouchForward", 1.0f, {0.0f, 1.0f}},
					{"rifleCrouchLeft", 1.0f, {-1.0f, 0.0f}},
					{"rifleCrouchRight", 1.0f, {1.0f, 0.0f}},
					{"rifleCrouchBackward", 1.0f, {0.0f, -1.0f}},
					{"rifleCrouchForwardLeft", 1.0f, {-1.0f, 1.0f}},
					{"rifleCrouchForwardRight", 1.0f, {1.0f, 1.0f}},
					{"rifleCrouchBackwardLeft", 1.0f, {-1.0f, -1.0f}},
					{"rifleCrouchBackwardRight", 1.0f, {1.0f, -1.0f}}
				},
				{ 0.0f, 0.0f },
				shanyungRifleCrouchWeights.data());
			shanyungFall = shanyungSkeleton->AddNodeSingle("fall");
			shanyungSkeleton->SetNodeWeight(shanyungFall, 0.0f);
			shanyungSkeleton->SetAnimate(true);

			shanyungSpineBones[0] = FindBone(*shanyungSkeleton, "spine_01");
			shanyungSpineBones[1] = FindBone(*shanyungSkeleton, "spine_02");
			shanyungSpineBones[2] = FindBone(*shanyungSkeleton, "spine_03");
			shanyungChestBone = shanyungSpineBones[2];
			shanyungRightHandBone = FindBone(*shanyungSkeleton, "hand_r");
			shanyungLeftHandBone = FindBone(*shanyungSkeleton, "hand_l");
			shanyungSkeleton->AddTwoBoneIkData(shanyungLeftHandBone, &leftHandIkPos, &leftHandIkRot);
			shanyungLeftArmIk = shanyungSkeleton->ikData;
			shanyungSkeleton->AddTwoBoneIkData(shanyungRightHandBone, &rightHandIkPos, &rightHandIkRot);
			shanyungBothArmsIk = std::move(shanyungSkeleton->ikData);
			shanyungSkeleton->ikData.clear();
		}
		{
			// The raw model has the barrel along +X with the muzzle at the +X end and its right side facing +Z
			const float gunScale = 0.16f;
			const glm::vec3 rawRightWrist = { -0.46f, -0.04f, 0.0f };
			Transform gunImportTransform;
			gunImportTransform.rotation = glm::angleAxis(-Math::Pi * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
			gunImportTransform.scale = gunScale;
			gunImportTransform.position = -(gunImportTransform.rotation * (rawRightWrist * gunScale));

			gunMesh = new MeshData();
			int objid = ObjImporter::Load("assets/examples/ultimate_gun_pack_by_quaternius/Ultimate Gun Pack - July 2019/OBJ/AssaultRifle_5.obj");
			ObjImporter::GenerateMeshData(objid, treeObjectVertexLayout, *gunMesh);
			MeshProcessor::TransformMesh(*gunMesh, gunImportTransform);
			{
				sf::VoxelVolumeData gunvv;
				gunvv.BuildFromMesh(*gunMesh, 0.01);
				sf::AmbientOcclusion::ComputeVertexAmbientOcclusion(*gunMesh, &gunvv);
			}

			gun = scene.CreateEntity();
			gun.AddComponent<Transform>();
			Mesh& m = gun.AddComponent<Mesh>(gunMesh, &genericMaterial);
			for (uint32_t i = 0; i < m.uniformOverrides.size(); i++)
				m.uniformOverrides[i]["color"].p = &gunColors[glm::min(i, 2u)];

			/* The left hand rotation comes from the rifle idle pose, where the gun is level and points forward,
			so the hand rotation there is already relative to the gun */
			shanyungSkeleton->SetNodeWeight(shanyungRifleCrouchBlendSpace, 0.0f);
			shanyungSkeleton->SetNodeWeight(shanyungBlendSpace, 0.0f);
			shanyungSkeleton->SetNodeWeight(shanyungRifleBlendSpace, 1.0f);
			shanyungSkeleton->UpdateAnimation(0.0f);
			leftHandRotInGun = shanyungSkeleton->GetBoneTransform(shanyungLeftHandBone).rotation;
			shanyungSkeleton->SetNodeWeight(shanyungBlendSpace, 1.0f);
			shanyungSkeleton->SetNodeWeight(shanyungRifleBlendSpace, 0.0f);
		}
		{
			crosshair = scene.CreateEntity();
			crosshair.AddComponent<ScreenCoordinates>().origin = { 0.5f, 0.5f };
			int svgId = SvgImporter::Load("assets/examples/crosshair.svg");
			if (svgId > -1)
				SvgImporter::GenerateVectorGraphic(svgId, crosshairGraphic);
			VectorImage& vi = crosshair.AddComponent<VectorImage>(&crosshairGraphic);
			vi.scale = CROSSHAIR_SCALE;
			vi.alignmentH = Alignment::Center;
			vi.alignmentV = Alignment::Center;
			crosshair.SetEnabled(false);
		}
		{
			fox = scene.CreateEntity();
			fox.AddComponent<Transform>();

			foxSkeleton = new SkeletonData();
			foxMesh = new MeshData();
			int gltfid = GltfImporter::Load("assets/examples/Fox.glb");
			GltfImporter::GenerateSkinnedMeshData(gltfid, characterVertexLayout, *foxMesh, *foxSkeleton);
			{
				Transform foxImportTransform;
				foxImportTransform.rotation = glm::quat(glm::vec3(0.0f, glm::radians(180.0f), 0.0f));
				foxImportTransform.scale = 0.01f;
				MeshProcessor::TransformMesh(*foxMesh, foxImportTransform);
				MeshProcessor::TransformSkeleton(*foxSkeleton, foxImportTransform);
				sf::VoxelVolumeData foxvv;
				foxvv.BuildFromMesh(*foxMesh, 0.005);
				sf::AmbientOcclusion::ComputeVertexAmbientOcclusion(*foxMesh, &foxvv);
			}
			SkinnedMesh& sm = fox.AddComponent<SkinnedMesh>(foxMesh, foxSkeleton, &genericMaterial);
			assert(sm.uniformOverrides.size() == 1);
			sm.uniformOverrides[0]["color"].p = &foxColor;

			foxCol = scene.CreateEntity();
			foxCol.AddComponent<Transform>();
			Collider& foxCollider = foxCol.AddComponent<Collider>();
			foxCollider.mode = CollisionMode::Sphere;
			foxCollider.data.sphere = Sphere();
			Sphere& col_sc = foxCollider.data.sphere;
			col_sc.radius = 0.3;
			col_sc.center = glm::vec3(0.0f, 0.6f, 0.0f);
			foxSphereSeparation = col_sc.center.y - col_sc.radius;

			foxWeights.resize(4);
			foxSpeedPerAnimation = { 0.0f, 1.5f, 6.0f };
			foxBlendSpace = foxSkeleton->AddNodeBlendSpace1D({ {"Survey", 1.0f, 0.0f}, {"Walk", 1.0f, 0.5f}, {"Run", 2.3f, 1.0f} }, 0.0f, foxWeights.data());
			foxSkeleton->SetAnimate(true);
		}

		fox.SetEnabled(false);
		foxCol.SetEnabled(false);

		gimbal.GetComponent<Transform>().position = glm::vec3(0.0, GIMBAL_OFFSET_SHANYUNG, 0.0);
		gimbal.GetComponent<Transform>().LookAt(glm::vec3(0.0, 1.0, 1.0), glm::vec3(0.0, 1.0, 0.0));

		cameraObject.GetComponent<Transform>().position = glm::vec3(0.0, GIMBAL_OFFSET_SHANYUNG, cameraDistance);
		cameraObject.GetComponent<Transform>().LookAt(glm::vec3(0.0, GIMBAL_OFFSET_SHANYUNG, 0.0), glm::vec3(0.0, 1.0, 0.0));

		localPlayerId = std::random_device()();
		if (!gameSocket.Open() || !gameSocket.EnableBroadcast() || !discoverySocket.Open(DISCOVERY_PORT, true))
		{
			printf("Network unavailable, playing alone\n");
			gameSocket.Close();
			discoverySocket.Close();
		}
		else
			printf("Playing as %08x on port %u\n", localPlayerId, gameSocket.GetPort());
	}

	void Game::Terminate()
	{
		PacketHeader leave = { PACKET_MAGIC, PacketType::Leave, localPlayerId };
		for (int i = 0; i < JOIN_SEND_COUNT; i++)
			SendToAllPlayers(&leave, sizeof(leave));
		while (!remotePlayers.empty())
			RemoveRemotePlayer((int)remotePlayers.size() - 1);
		gameSocket.Close();
		discoverySocket.Close();

		scene.DestroyEntity(gimbal);
		scene.DestroyEntity(cameraObject);
		scene.DestroyEntity(shanyung);
		scene.DestroyEntity(fox);
		scene.DestroyEntity(gun);
		scene.DestroyEntity(crosshair);
		terrain.Destroy(scene);

		delete gunMesh;

		delete shanyungMesh;
		delete shanyungSkeleton;
		delete foxMesh;
		delete foxSkeleton;
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		if (Input::KeyDown(Input::KeyCode::Left) || Input::KeyDown(Input::KeyCode::Right))
			SwitchCharacter();

		glm::vec2 inputVector = { 0.0f, 0.0f };
		if (Input::Key(Input::KeyCode::A))
			inputVector.x = -1.0f;
		if (Input::Key(Input::KeyCode::D))
			inputVector.x = 1.0f;
		if (Input::Key(Input::KeyCode::S))
			inputVector.y = -1.0f;
		if (Input::Key(Input::KeyCode::W))
			inputVector.y = 1.0f;
		if (inputVector.x != 0.0f || inputVector.y != 0.0f)
			inputVector = glm::normalize(inputVector);

		bool inputVectorEnoughToRotate = glm::abs(inputVector.x) > 0.2f | glm::abs(inputVector.y) > 0.2f;

		if (shanyung.IsEnabled())
		{
			shanyungIsAiming = forceAim || Input::MouseButton(1);

			if (shanyungIsAiming)
			{
				glm::vec2 targetRifleBlendSpacePos = { 0.0f, 0.0f };
				if (Input::Key(Input::KeyCode::D))
					targetRifleBlendSpacePos += glm::vec2(1.0f, 0.0f);
				if (Input::Key(Input::KeyCode::A))
					targetRifleBlendSpacePos -= glm::vec2(1.0f, 0.0f);
				if (Input::Key(Input::KeyCode::W))
					targetRifleBlendSpacePos += glm::vec2(0.0f, 1.0f);
				if (Input::Key(Input::KeyCode::S))
					targetRifleBlendSpacePos -= glm::vec2(0.0f, 1.0f);

				if (Input::KeyDown(Input::KeyCode::C))
					shanyungIsCrouching = !shanyungIsCrouching;

				shanyungRifleBlendSpaceCurrentPos = glm::mix(shanyungRifleBlendSpaceCurrentPos, targetRifleBlendSpacePos, deltaTime * 7.0f);
			}
			else
			{
				shanyungIsCrouching = false;
				float targetBlendSpacePos = 0.0f;
				if (Input::Key(Input::KeyCode::A) || Input::Key(Input::KeyCode::D) || Input::Key(Input::KeyCode::W) || Input::Key(Input::KeyCode::S))
					targetBlendSpacePos += 0.5;
				if (Input::Key(Input::KeyCode::LeftShift))
					targetBlendSpacePos *= 2.0f;

				shanyungBlendSpaceCurrentPos.x = glm::mix(shanyungBlendSpaceCurrentPos.x, targetBlendSpacePos, deltaTime * 7.0f);
			}

			shanyungAimingWeight = glm::mix(shanyungAimingWeight, shanyungIsAiming ? 1.0f : 0.0f, deltaTime * 7.0f);
			shanyungCrouchWeight = glm::mix(shanyungCrouchWeight, shanyungIsCrouching ? 1.0f : 0.0f, deltaTime * 7.0f);
			shanyungFallingWeight = glm::mix(shanyungFallingWeight, shanyungVerticalSpeed > SHANYUNG_FALL_SPEED ? 1.0f : 0.0f, deltaTime * 7.0f);

			// Falling takes its share first, aiming and crouching split what is left
			float notFallingWeight = 1.0f - shanyungFallingWeight;
			shanyungSkeleton->SetNodeWeight(shanyungFall, shanyungFallingWeight);
			shanyungSkeleton->SetNodeWeight(shanyungBlendSpace, notFallingWeight * (1.0f - shanyungAimingWeight));
			shanyungSkeleton->SetNodeWeight(shanyungRifleBlendSpace, notFallingWeight * shanyungAimingWeight * (1.0f - shanyungCrouchWeight));
			shanyungSkeleton->SetNodeWeight(shanyungRifleCrouchBlendSpace, notFallingWeight * shanyungAimingWeight * shanyungCrouchWeight);

			shanyungSkeleton->SetBlendSpace2DPosition(shanyungBlendSpace, shanyungBlendSpaceCurrentPos);
			shanyungSkeleton->SetBlendSpace2DPosition(shanyungRifleBlendSpace, shanyungRifleBlendSpaceCurrentPos);
			shanyungSkeleton->SetBlendSpace2DPosition(shanyungRifleCrouchBlendSpace, shanyungRifleBlendSpaceCurrentPos);
			shanyungSkeleton->UpdateAnimation(deltaTime);
			Transform& e_t = shanyung.GetComponent<Transform>();

			float targetSpeed;
			glm::vec2 targetSpeedRifle;
			Math::WeightedBlend(shanyungSpeedPerAnimation.data(), shanyungWeights.data(), shanyungWeights.size(), targetSpeed);
			Math::WeightedBlend(shanyungRifleSpeedPerAnimation.data(), shanyungRifleWeights.data(), shanyungRifleWeights.size(), targetSpeedRifle);

			glm::vec3 disp;
			if (shanyungIsAiming)
			{
				e_t.rotation = glm::slerp(e_t.rotation, glm::quat(glm::vec3(0.0f, targetGimbalRotation.y, 0.0f)), deltaTime * 8.0f);
				disp = (-e_t.Forward() * targetSpeedRifle.y - e_t.Right() * targetSpeedRifle.x) * deltaTime;
			}
			else
			{
				glm::vec3 camForwardFlat = cameraObject.GetComponent<Transform>().Forward();
				camForwardFlat.y = 0;
				camForwardFlat = glm::normalize(camForwardFlat);
				glm::vec3 camRightFlat = glm::cross(camForwardFlat, glm::vec3(0.0f, 1.0f, 0.0f));
				glm::vec3 lookDir = -inputVector.y * camForwardFlat - inputVector.x * camRightFlat;
				e_t.rotation = glm::slerp(e_t.rotation, glm::quatLookAt(lookDir, glm::vec3(0.0f, 1.0f, 0.0f)), deltaTime * (inputVectorEnoughToRotate ? 1.0f : 0.0f) * 4.0f);
				disp = -e_t.Forward() * targetSpeed * deltaTime;
			}

			MoveCharacter(shanyung, disp);

			float outT = CharacterStepCastShanyung(shanyung);
			glm::vec3 temp = e_t.position;
			float heightA = outT;
			e_t.position += e_t.Forward() * 0.001f;
			float heightB = CharacterStepCastShanyung(shanyung);
			float heightDiff = heightB - heightA;
			/* The ground angle, in the same units as the slope clips in the blend space */
			float targetBlendSpacePos = glm::clamp(glm::degrees(glm::atan(heightDiff, 0.001f)) / SHANYUNG_SLOPE_RANGE, -1.0f, 1.0f);
			shanyungBlendSpaceCurrentPos.y = glm::mix(shanyungBlendSpaceCurrentPos.y, targetBlendSpacePos, deltaTime * 7.0f);
			if (shanyungBlendSpaceCurrentPos.x < 0.5f)
			{
				shanyungBlendSpaceCurrentPos.y *= (shanyungBlendSpaceCurrentPos.x * 2.0f);
			}
			e_t.position = temp;

			if (outT <= (shanyungVerticalSpeed != 0.0f ? shanyungCapsuleSeparation : (shanyungCapsuleSeparation + 0.3f)))
			{
				e_t.position.y += shanyungCapsuleSeparation - outT;
				shanyungVerticalSpeed = 0.0f;
			}
			else
			{
				shanyungVerticalSpeed += 9.8f * deltaTime;
				e_t.position.y -= shanyungVerticalSpeed * deltaTime;
			}
			float aimCameraHeight = shanyungCrouchWeight * 0.75f + (1.0f - shanyungCrouchWeight) * 1.15f;
			shanyungAimCameraPosition = e_t.position + e_t.Up() * aimCameraHeight - e_t.Right() * 0.6f + e_t.Forward() * 0.5f;
			// Renderer::Debug::AddLine(shanyungAimCameraPosition, shanyungAimCameraPosition + glm::vec3(0.0f, 0.2f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f));

			UpdateCamera(deltaTime, shanyung, GIMBAL_OFFSET_SHANYUNG);
			UpdateShanyungGun(deltaTime);
		}
		else if (fox.IsEnabled())
		{
			float targetBlendSpaceX = 0.0f;
			if (Input::Key(Input::KeyCode::A) || Input::Key(Input::KeyCode::D) || Input::Key(Input::KeyCode::W) || Input::Key(Input::KeyCode::S))
				targetBlendSpaceX += 0.5;
			if (Input::Key(Input::KeyCode::LeftShift))
				targetBlendSpaceX *= 2.0f;

			foxBlendSpaceCurrentPos = glm::mix(foxBlendSpaceCurrentPos, targetBlendSpaceX, deltaTime * 7.0f);
			foxSkeleton->SetBlendSpace1DPosition(foxBlendSpace, foxBlendSpaceCurrentPos);
			foxSkeleton->UpdateAnimation(deltaTime);
			Transform& e_t = fox.GetComponent<Transform>();

			float targetSpeed;
			Math::WeightedBlend(foxSpeedPerAnimation.data(), foxWeights.data(), foxWeights.size(), targetSpeed);
			glm::vec3 camForwardFlat = cameraObject.GetComponent<Transform>().Forward();
			camForwardFlat.y = 0;
			camForwardFlat = glm::normalize(camForwardFlat);
			glm::vec3 camRightFlat = glm::cross(camForwardFlat, glm::vec3(0.0f, 1.0f, 0.0f));
			glm::vec3 disp = e_t.Forward() * targetSpeed * deltaTime;

			Transform& col_t = foxCol.GetComponent<Transform>();
			col_t.position = e_t.position;
			bool collidedWithWall = MoveCharacter(foxCol, disp);
			e_t.position = col_t.position;
			float outT = CharacterStepCastFox(foxCol);
			if (outT <= (foxVerticalSpeed != 0.0f ? foxSphereSeparation : (foxSphereSeparation + 0.3f)))
			{
				e_t.position.y += foxSphereSeparation - outT;
				foxVerticalSpeed = 0.0f;

				// sample again for inclination
				col_t.position = e_t.position + e_t.Forward() * 0.001f;
				outT = CharacterStepCastFox(foxCol);
				col_t.position.y += foxSphereSeparation - outT;

				glm::vec3 deltaForward = col_t.position - e_t.position;
				if (collidedWithWall)
					deltaForward.y = 0.0f;

				if (inputVectorEnoughToRotate)
					e_t.rotation = glm::slerp(e_t.rotation,
						glm::quatLookAt(camForwardFlat * inputVector.y + camRightFlat * inputVector.x, glm::vec3(0.0f, 1.0f, 0.0f)) *
						glm::quatLookAt(glm::normalize(glm::vec3(0.0f, deltaForward.y, -0.001f)),
							glm::vec3(0.0f, 1.0f, 0.0f)), deltaTime * 5.0f);

			}
			else
			{
				foxVerticalSpeed += 9.8f * deltaTime;
				e_t.position.y -= foxVerticalSpeed * deltaTime;
			}

			UpdateCamera(deltaTime, fox, GIMBAL_OFFSET_FOX);
		}

		for (int i = (int) tracers.size() - 1; i >= 0; i--)
		{
			Renderer::Debug::AddLine(tracers[i].from, tracers[i].to, glm::vec3(1.0f, 0.85f, 0.4f));
			tracers[i].life -= deltaTime;
			if (tracers[i].life <= 0.0f)
				tracers.erase(tracers.begin() + i);
		}

		UpdateNetwork(deltaTime);
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Character"))
			{
				if (ImGui::MenuItem("Shanyung", "Right/Left arrow", shanyung.IsEnabled()))
					SwitchCharacter();
				if (ImGui::MenuItem("Fox", "Right/Left arrow", fox.IsEnabled()))
					SwitchCharacter();
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Gun"))
			{
				ImGui::MenuItem("Force aim", NULL, &forceAim);
				ImGui::MenuItem("Show muzzle", NULL, &showMuzzle);
				ImGui::Separator();
				ImGui::TextDisabled("Gun space: X left, Y up, Z along the barrel");
				ImGui::DragFloat3("Left hand", &leftHandPosInGun.x, 0.002f);
				ImGui::MenuItem("Override right hand offset", NULL, &overrideRightHandOffset);
				ImGui::BeginDisabled(!overrideRightHandOffset);
				ImGui::DragFloat3("Right hand offset", &rightHandOffsetInGun.x, 0.002f);
				ImGui::EndDisabled();
				ImGui::DragFloat3("Muzzle", &gunMuzzle.x, 0.002f);
				ImGui::Separator();
				ImGui::DragFloat3("Gun in hand position", &gunInHandOffset.position.x, 0.002f);
				if (ImGui::DragFloat3("Gun in hand rotation", &gunInHandEuler.x, 0.2f))
					gunInHandOffset.rotation = glm::quat(glm::radians(gunInHandEuler));
				ImGui::TextDisabled("Chest bone space");
				ImGui::DragFloat3("Gun on back position", &gunBackOffset.position.x, 0.002f);
				if (ImGui::DragFloat3("Gun on back rotation", &gunBackEuler.x, 0.2f))
					gunBackOffset.rotation = glm::quat(glm::radians(gunBackEuler));
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Network"))
			{
				if (gameSocket.IsOpen())
					ImGui::Text("Playing as %08x on port %u", localPlayerId, gameSocket.GetPort());
				else
					ImGui::TextDisabled("Network unavailable");
				ImGui::Separator();
				ImGui::Text("%u other players", (uint32_t)remotePlayers.size());
				for (const RemotePlayer& rp : remotePlayers)
					ImGui::Text("%08x  %s", rp.id, rp.address.ToString().c_str());
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
	}
}