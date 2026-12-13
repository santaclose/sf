#pragma once

#include <glm/glm.hpp>
#include <random>
#include <vector>
#include <algorithm>
#include <MeshProcessor.h>
#include <AmbientOcclusion.h>
#include <Geometry/Ray.h>
#include <Scene/Scene.h>
#include <Scene/Entity.h>
#include <EntityIntersect.h>
#include <Math.hpp>

namespace sf
{
	/* A texture painted where its splatmap channel is, repeating every tileSize meters */
	struct TerrainLayer
	{
		std::string albedoFilePath;
		float tileSize = 4.0f;
	};

	struct Terrain
	{
		static constexpr uint32_t LayerCount = 4;
		Buffer::Layout vertexBufferLayout;
		Bitmap heightmap;
		/* White until BakeAmbientOcclusion is called */
		Bitmap aoBitmap;
		/* Each channel is a layer's weight, same size and orientation as the heightmap */
		Bitmap splatmap;
		Bitmap layerAlbedos[LayerCount];
		glm::vec4 layerTileSizes;
		glm::vec3 origin;
		Material material;
		Entity entity;
		MeshData mesh;
		uint32_t heightmapResolution;
		float heightmapPixelSize;
		float maxHeight;
		/* World space height of the highest pixel */
		float highestPoint;

		void Create(Scene& scene, const std::string& heightmapFilePath, float heightmapPixelSize, float maxHeight, uint32_t heightmapPixelsPerPatch, const glm::vec3& origin)
		{
			this->vertexBufferLayout = Buffer::Layout({Buffer::Component::Position, Buffer::Component::UV});
			this->origin = origin;
			this->maxHeight = maxHeight;
			this->heightmapPixelSize = heightmapPixelSize;
			this->heightmap.CreateFromFile(heightmapFilePath);
			assert(this->heightmap.width == this->heightmap.height);
			assert(this->heightmap.dataType == DataType::u16);
			assert(this->heightmap.channelCount == 1);
			this->heightmapResolution = this->heightmap.width;
			const uint16_t* heights = (const uint16_t*) this->heightmap.buffer;
			uint16_t highestPixel = *std::max_element(heights, heights + this->heightmapResolution * this->heightmapResolution);
			this->highestPoint = this->origin.y + (float) highestPixel / 65535.0f * this->maxHeight;
			uint8_t noOcclusion = 255;
			this->aoBitmap.CreateSolid(DataType::u8, 1, this->heightmapResolution, this->heightmapResolution, 1, &noOcclusion);
			uint32_t patchCount = this->heightmapResolution / heightmapPixelsPerPatch;

			this->material.vertShaderFilePath = "assets/shaders/terrain.vert";
			this->material.tescShaderFilePath = "assets/shaders/terrain.tesc";
			this->material.teseShaderFilePath = "assets/shaders/terrain.tese";
			this->material.fragShaderFilePath = "assets/shaders/terrain.frag";
			this->material.tessSpacing = "equal_spacing";
			this->material.tessWinding = "ccw";
			this->material.tessPatchVertexCount = 4;
			this->material.uniforms["heightmapTexture"].dataType = DataType::bitmap;
			this->material.uniforms["heightmapTexture"].data.p = &this->heightmap;
			this->material.uniforms["aoTexture"].dataType = DataType::bitmap;
			this->material.uniforms["aoTexture"].data.p = &this->aoBitmap;
			// this->material.uniforms["heightmapRes"].dataType = DataType::u32;
			// this->material.uniforms["heightmapRes"].data.u32 = this->heightmapResolution;
			this->material.uniforms["maxHeight"].dataType = DataType::f32;
			this->material.uniforms["maxHeight"].data.f32 = this->maxHeight;
			// this->material.drawMode = MaterialDrawMode::Lines;

			MeshProcessor::GenerateGrid(this->vertexBufferLayout, this->mesh, patchCount + 1, patchCount + 1, this->heightmapResolution, this->heightmapResolution, heightmapPixelSize * ((float)(this->heightmapResolution - 1) / (float)patchCount), true);

			this->entity = scene.CreateEntity();
			Transform& e_t = this->entity.AddComponent<Transform>();
			e_t.position = this->origin;
			this->entity.AddComponent<Mesh>(&this->mesh, &this->material);
		}

		/* Call it before the terrain is first drawn, like BakeAmbientOcclusion. Layer i is drawn where the splatmap's
		channel i (R, G, B, A) is, the terrain stays grey without it */
		void SetLayers(const std::string& splatmapFilePath, const TerrainLayer (&layers)[LayerCount])
		{
			this->splatmap.CreateFromFile(splatmapFilePath, false);
			assert(this->splatmap.width == this->heightmapResolution && this->splatmap.height == this->heightmapResolution);
			assert(this->splatmap.channelCount == 4);
			this->material.uniforms["useLayers"].dataType = DataType::b;
			this->material.uniforms["useLayers"].data.u32 = 1;
			this->material.uniforms["splatmapTexture"].dataType = DataType::bitmap;
			this->material.uniforms["splatmapTexture"].data.p = &this->splatmap;
			for (uint32_t i = 0; i < LayerCount; i++)
			{
				this->layerAlbedos[i].CreateFromFile(layers[i].albedoFilePath);
				std::string name = "layerAlbedo" + std::to_string(i);
				this->material.uniforms[name].dataType = DataType::bitmap;
				this->material.uniforms[name].data.p = &this->layerAlbedos[i];
				this->layerTileSizes[i] = layers[i].tileSize;
			}
			this->material.uniforms["layerTileSizes"].dataType = DataType::vec4f32;
			this->material.uniforms["layerTileSizes"].data.p = &this->layerTileSizes;
		}

		/* Call it before the terrain is first drawn, its texture is uploaded then. Rays start rayOriginOffset above
		each pixel and are blocked by the terrain and the scene's static colliders */
		void BakeAmbientOcclusion(Scene& scene, const VertexAmbientOcclusionBakerConfig* config = nullptr)
		{
			VertexAmbientOcclusionBakerConfig autoConfig;
			if (config == nullptr)
			{
				/* Rays reach 64 pixels instead of the whole terrain, every pixel casting rays that far would be too slow */
				autoConfig.rayCount = 128;
				autoConfig.rayDistance = 64.0f * this->heightmapPixelSize;
				autoConfig.falloff = autoConfig.rayDistance * 1.1f;
				autoConfig.denoisePasses = 30;
				autoConfig.onlyCastRaysUpwards = true;
				config = &autoConfig;
			}

			uint32_t width = this->heightmap.width;
			uint32_t height = this->heightmap.height;

			#pragma omp parallel for
			for (int j = 0; j < (int) height; j++)
			{
				/* Same directions as Random::UnitVec3, with a generator per row so threads don't share one and every bake is the same */
				std::mt19937 generator(j);
				std::uniform_real_distribution<float> unitInterval(0.0f, 1.0f);
				std::vector<std::pair<bool, float>> rayResults(config->rayCount);
				std::vector<Entity> nearbyColliders;
				for (uint32_t i = 0; i < width; i++)
				{
					glm::vec3 rayOrigin = this->origin + glm::vec3((float) i * this->heightmapPixelSize, 0.0f, -(float) j * this->heightmapPixelSize);
					rayOrigin.y = HeightAtPixel((float) i, (float) j) + config->rayOriginOffset;
					for (int r = 0; r < config->rayCount; r++)
					{
						float phi = unitInterval(generator) * Math::Pi * 2.0f;
						float cosTheta = unitInterval(generator) * 2.0f - 1.0f;
						float sinTheta = glm::sqrt(1.0f - cosTheta * cosTheta);
						glm::vec3 rayDir = glm::vec3(sinTheta * glm::cos(phi), sinTheta * glm::sin(phi), cosTheta);
						if (config->onlyCastRaysUpwards && rayDir.y < 0.0f)
							rayDir.y = -rayDir.y;

						Geometry::RayHit terrainHit;
						bool didHit = RayCast(rayOrigin, rayDir, &terrainHit, config->rayDistance);
						float distance = didHit ? terrainHit.distance : config->rayDistance;
						/* Static colliders only occlude when they're closer than the terrain */
						scene.QueryStaticColliders(rayOrigin, rayDir, distance, nearbyColliders);
						for (Entity collider : nearbyColliders)
						{
							Geometry::RayHit rh;
							if (EntityIntersect::Ray(rayOrigin, rayDir, collider, &rh) && rh.distance <= distance)
							{
								didHit = true;
								distance = rh.distance;
							}
						}
						rayResults[r] = { didHit, glm::min(distance, config->rayDistance) };
					}
					float ao = AmbientOcclusion::ComputeOcclusion(rayResults, config->rayDistance, config->falloff);
					uint8_t aou8 = (uint8_t) (ao * 255.0f);
					this->aoBitmap.SetPixel(glm::uvec2(i, j), &aou8);
				}
			}

			AmbientOcclusion::DenoiseBitmap(this->aoBitmap, config->denoisePasses, config->denoiseWeight);
		}

		/* World space height at a point given in pixels, interpolated between pixels like the terrain's texture sampling */
		float HeightAtPixel(float x, float y) const
		{
			uint32_t width = this->heightmapResolution;
			const uint16_t* heights = (const uint16_t*) this->heightmap.buffer;
			x = glm::clamp(x, 0.0f, (float) (width - 1));
			y = glm::clamp(y, 0.0f, (float) (width - 1));
			uint32_t x0 = (uint32_t) x;
			uint32_t y0 = (uint32_t) y;
			uint32_t x1 = glm::min(x0 + 1, width - 1);
			uint32_t y1 = glm::min(y0 + 1, width - 1);
			float fx = x - (float) x0;
			float fy = y - (float) y0;
			float h = glm::mix(
				glm::mix((float) heights[y0 * width + x0], (float) heights[y0 * width + x1], fx),
				glm::mix((float) heights[y1 * width + x0], (float) heights[y1 * width + x1], fx), fy);
			return this->origin.y + h / 65535.0f * this->maxHeight;
		}

		/* World space height under point, its y is ignored. Off the terrain outHeight is the nearest edge's height and
		it returns false */
		bool Sample(const glm::vec3 point, float& outHeight) const
		{
			float x = (point.x - this->origin.x) / this->heightmapPixelSize;
			float y = (this->origin.z - point.z) / this->heightmapPixelSize;
			outHeight = HeightAtPixel(x, y);
			float last = (float) (this->heightmapResolution - 1);
			return x >= 0.0f && y >= 0.0f && x <= last && y <= last;
		}

		/* First hit of a ray with the interpolated heightmap, rayDir normalized. The ray is clipped to the terrain's bounds,
		from its lowest to its highest point, then marched in steps of half a pixel to the first point below the terrain,
		and the last step is halved around it so the distance doesn't snap to the step size. A ray starting below the
		terrain hits where it starts. The normal is the heightmap's slope at the hit */
		bool RayCast(const glm::vec3& rayOrigin, const glm::vec3& rayDir, Geometry::RayHit* out, float maxDistance = INFINITY) const
		{
			float size = (float) (this->heightmapResolution - 1) * this->heightmapPixelSize;
			glm::vec3 boundsMin = { this->origin.x, this->origin.y, this->origin.z - size };
			glm::vec3 boundsMax = { this->origin.x + size, this->highestPoint, this->origin.z };
			float tStart = 0.0f;
			float tEnd = maxDistance;
			for (int axis = 0; axis < 3; axis++)
			{
				if (rayDir[axis] == 0.0f)
				{
					if (rayOrigin[axis] < boundsMin[axis] || rayOrigin[axis] > boundsMax[axis])
						return false;
					continue;
				}
				float t0 = (boundsMin[axis] - rayOrigin[axis]) / rayDir[axis];
				float t1 = (boundsMax[axis] - rayOrigin[axis]) / rayDir[axis];
				tStart = glm::max(tStart, glm::min(t0, t1));
				tEnd = glm::min(tEnd, glm::max(t0, t1));
			}
			if (tStart > tEnd)
				return false;

			auto belowTerrain = [&](float t)
			{
				glm::vec3 p = rayOrigin + rayDir * t;
				return p.y < HeightAtPixel((p.x - this->origin.x) / this->heightmapPixelSize, (this->origin.z - p.z) / this->heightmapPixelSize);
			};
			float step = this->heightmapPixelSize * 0.5f;
			float above = tStart;
			float below = -1.0f;
			if (belowTerrain(tStart))
				below = tStart;
			else
			{
				for (float t = glm::min(tStart + step, tEnd); ; t = glm::min(t + step, tEnd))
				{
					if (belowTerrain(t))
					{
						below = t;
						break;
					}
					if (t >= tEnd)
						return false;
					above = t;
				}
				for (int i = 0; i < 10; i++)
				{
					float middle = (above + below) * 0.5f;
					if (belowTerrain(middle))
						below = middle;
					else
						above = middle;
				}
			}

			if (out != nullptr)
			{
				out->distance = below;
				out->point = rayOrigin + rayDir * below;
				float x = (out->point.x - this->origin.x) / this->heightmapPixelSize;
				float y = (this->origin.z - out->point.z) / this->heightmapPixelSize;
				/* Pixel y grows against z */
				float slopeX = (HeightAtPixel(x + 0.5f, y) - HeightAtPixel(x - 0.5f, y)) / this->heightmapPixelSize;
				float slopeZ = -(HeightAtPixel(x, y + 0.5f) - HeightAtPixel(x, y - 0.5f)) / this->heightmapPixelSize;
				out->normal = glm::normalize(glm::vec3(-slopeX, 1.0f, -slopeZ));
			}
			return true;
		}

		/* Earliest hit of a sphere moving by disp against the heightmap's triangles, each cell split along its diagonal
		from pixel (i, j) to (i + 1, j + 1). out->distance is measured along disp. A sphere already touching the terrain
		where it starts isn't detected */
		bool MovingSphereCast(const Sphere& sphere, const glm::vec3& disp, Geometry::RayHit* out) const
		{
			float length = glm::length(disp);
			if (length == 0.0f)
				return false;
			glm::vec3 dir = disp / length;
			int32_t resolution = (int32_t) this->heightmapResolution;
			const uint16_t* heights = (const uint16_t*) this->heightmap.buffer;
			auto vertexAt = [&](int32_t i, int32_t j)
			{
				float height = (float) heights[j * resolution + i] / 65535.0f * this->maxHeight;
				return this->origin + glm::vec3((float) i * this->heightmapPixelSize, height, -(float) j * this->heightmapPixelSize);
			};

			/* The path is tested in pieces a few pixels long, in order. A triangle hit earlier than the end of a piece is
			inside that piece's bounds or an earlier one's, so the first piece with such a hit has the earliest one */
			uint32_t pieceCount = (uint32_t) glm::ceil(length / (this->heightmapPixelSize * 4.0f));
			Geometry::RayHit closest;
			closest.distance = INFINITY;
			for (uint32_t piece = 0; piece < pieceCount; piece++)
			{
				float pieceStart = length * (float) piece / (float) pieceCount;
				float pieceEnd = length * (float) (piece + 1) / (float) pieceCount;
				glm::vec3 a = sphere.center + dir * pieceStart;
				glm::vec3 b = sphere.center + dir * pieceEnd;
				glm::vec3 boundsMin = glm::min(a, b) - sphere.radius;
				glm::vec3 boundsMax = glm::max(a, b) + sphere.radius;
				/* Cells touching the bounds, i grows with x and j against z */
				int32_t iMin = glm::max((int32_t) glm::floor((boundsMin.x - this->origin.x) / this->heightmapPixelSize), 0);
				int32_t iMax = glm::min((int32_t) glm::ceil((boundsMax.x - this->origin.x) / this->heightmapPixelSize), resolution - 1);
				int32_t jMin = glm::max((int32_t) glm::floor((this->origin.z - boundsMax.z) / this->heightmapPixelSize), 0);
				int32_t jMax = glm::min((int32_t) glm::ceil((this->origin.z - boundsMin.z) / this->heightmapPixelSize), resolution - 1);
				for (int32_t j = jMin; j < jMax; j++)
				{
					for (int32_t i = iMin; i < iMax; i++)
					{
						glm::vec3 v00 = vertexAt(i, j);
						glm::vec3 v10 = vertexAt(i + 1, j);
						glm::vec3 v11 = vertexAt(i + 1, j + 1);
						glm::vec3 v01 = vertexAt(i, j + 1);
						/* A cell below or above the bounds can't be touched */
						float cellLow = glm::min(glm::min(v00.y, v10.y), glm::min(v11.y, v01.y));
						float cellHigh = glm::max(glm::max(v00.y, v10.y), glm::max(v11.y, v01.y));
						if (cellHigh < boundsMin.y || cellLow > boundsMax.y)
							continue;
						/* Wound so their normals point up, MovingSphereTriangle ignores back faces */
						Geometry::RayHit rh;
						if (Geometry::MovingSphereTriangle(sphere, disp, v00, v10, v11, &rh) && rh.distance < closest.distance)
							closest = rh;
						if (Geometry::MovingSphereTriangle(sphere, disp, v00, v11, v01, &rh) && rh.distance < closest.distance)
							closest = rh;
					}
				}
				if (closest.distance <= pieceEnd)
					break;
			}
			if (closest.distance > length)
				return false;
			*out = closest;
			return true;
		}

		void Destroy(Scene& scene)
		{
			scene.DestroyEntity(this->entity);
		}
	};
}