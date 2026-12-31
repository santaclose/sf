#include "AmbientOcclusion.h"

#include <Random.h>
#include <Geometry/Geometry.h>

namespace
{
	/* Makes the ray hit the plane if nothing closer did. An origin already below it, like a vertex at the bottom of
	the mesh moved by rayOriginOffset, hits at distance 0 */
	void HitBottomPlane(const glm::vec3& rayOrigin, const glm::vec3& rayDir, float planeHeight, float rayDistance, bool& didHit, float& distance)
	{
		if (rayDir.y >= 0.0f)
			return;
		float planeDistance = glm::max((planeHeight - rayOrigin.y) / rayDir.y, 0.0f);
		if (planeDistance < rayDistance && (!didHit || planeDistance < distance))
		{
			didHit = true;
			distance = planeDistance;
		}
	}
}

float sf::AmbientOcclusion::ComputeOcclusion(const std::vector<std::pair<bool, float>>& rayResults, float maxDistance, float falloff)
{
	float brightness = 1.0f;
	int hit_count = 0;
	for (const auto& r : rayResults)
	{
		if (r.first) // did hit
		{
			float normalizedDistance = r.second / maxDistance;
			float occlusion = 1.0f - std::pow(normalizedDistance, falloff);
			brightness -= occlusion / (float)rayResults.size();
		}
	}

	brightness = glm::min(1.0f, brightness * glm::sqrt(2.0f));
	return brightness;
}

void sf::AmbientOcclusion::ComputeVertexAmbientOcclusion(MeshData& mesh, const VoxelVolumeData* voxelVolume, const VertexAmbientOcclusionBakerConfig* config)
{
	DataType positionDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	DataType aoDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::AO)->dataType;

	assert(positionDataType == DataType::vec3f32);
	assert(aoDataType == DataType::f32);

	glm::vec3 boundsMin, boundsMax;
	if (voxelVolume != nullptr)
	{
		boundsMin = voxelVolume->GetAABMin();
		boundsMax = voxelVolume->GetAABMax();
	}
	else
	{
		boundsMin = boundsMax = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0);
		for (int i = 1; i < mesh.vertexCount; i++)
		{
			glm::vec3 vertexPos = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);
			boundsMin = glm::min(boundsMin, vertexPos);
			boundsMax = glm::max(boundsMax, vertexPos);
		}
	}

	VertexAmbientOcclusionBakerConfig autoConfig;
	if (config != nullptr)
		autoConfig = *config;
	if (autoConfig.autoConfigure)
	{
		/* Capped so the far parts of something big, like the leaves of a tree, don't darken each other */
		autoConfig.rayDistance = glm::min(3.0f, glm::length(boundsMax - boundsMin));
		/* Exponent of the occlusion curve, higher makes distant hits occlude more. ComputeOcclusion already divides
		distances by rayDistance, so the same value works for any mesh size */
		autoConfig.falloff = 3.3f;
	}
	config = &autoConfig;

	#pragma omp parallel for
	for (int q = 0; q < mesh.vertexCount; q++)
	{
		glm::vec3 vertexPos = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, q);
		float* aoTarget = mesh.AccessVertexComponent<float>(Buffer::Component::AO, q);

		std::vector<std::pair<bool, float>> rayResults(config->rayCount);
		for (int i = 0; i < config->rayCount; i++)
		{
			glm::vec3 rayDir = Random::UnitVec3();
			glm::vec3 rayOrigin = vertexPos + (rayDir * config->rayOriginOffset);

			bool didHit = false;
			float distance = config->rayDistance;
			if (voxelVolume != nullptr)
			{
				didHit = voxelVolume->CastRay(rayOrigin, rayDir, true, &distance) != nullptr;
				if (distance > config->rayDistance)
					distance = config->rayDistance;
			}
			else
			{
				for (int j = 0; j < mesh.indexCount; j += 3) // for each face, keep the closest intersection
				{
					if (mesh.indexBuffer[j + 0] == q || mesh.indexBuffer[j + 1] == q || mesh.indexBuffer[j + 2] == q)
						continue; // current vertex belongs to this face

					const glm::vec3& a = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 0]);
					const glm::vec3& b = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 1]);
					const glm::vec3& c = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 2]);

					/* Faces block rays from both sides like voxels do, but IntersectRayTriangle only hits the front */
					Geometry::RayHit rh;
					if (Geometry::IntersectRayTriangle(rayOrigin, rayDir, a, b, c, &rh) ||
						Geometry::IntersectRayTriangle(rayOrigin, rayDir, a, c, b, &rh))
					{
						didHit = true;
						distance = glm::min(distance, rh.distance);
					}
				}
			}
			if (config->bottomPlane)
				HitBottomPlane(rayOrigin, rayDir, boundsMin.y, config->rayDistance, didHit, distance);
			rayResults[i] = { didHit, distance };
		}
		*aoTarget = ComputeOcclusion(rayResults, config->rayDistance, config->falloff);
	}

	for (int pass = 0; pass < config->denoisePasses; pass++)
	{
		for (int i = 0; i < mesh.indexCount; i += 3)
		{
			float average =
				(*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 0]) +
					*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 1]) +
					*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 2])) / 3.0f;

			*mesh.AccessVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 0]) = glm::mix(*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 0]), average, config->denoiseWeight);
			*mesh.AccessVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 1]) = glm::mix(*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 1]), average, config->denoiseWeight);
			*mesh.AccessVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 2]) = glm::mix(*mesh.ReadVertexComponent<float>(Buffer::Component::AO, mesh.indexBuffer[i + 2]), average, config->denoiseWeight);
		}
	}
}

void sf::AmbientOcclusion::AmbientOcclusionBitmapFromVoxelVolume(const VoxelVolumeData& voxelVolume, Bitmap& bitmap, const VertexAmbientOcclusionBakerConfig* config)
{
	glm::uvec3 res = voxelVolume.voxelCountPerAxis;
	bitmap.Destroy();
	bitmap.CreateSolid(DataType::u8, 1, res.x, res.y, res.z);
	assert(bitmap.width == voxelVolume.voxelCountPerAxis.x);
	assert(bitmap.height == voxelVolume.voxelCountPerAxis.y);
	assert(bitmap.depth == voxelVolume.voxelCountPerAxis.z);

	VertexAmbientOcclusionBakerConfig autoConfig;
	if (config != nullptr)
	{
		autoConfig = *config;
	}
	else
	{
		autoConfig.denoisePasses = 30;
		autoConfig.bottomPlane = true;
	}
	if (autoConfig.autoConfigure)
	{
		/* Capped at about the height of a room. With a building's size, every ceiling counts as close and interiors turn black */
		autoConfig.rayDistance = glm::min(3.0f, glm::length(voxelVolume.GetAABMax() - voxelVolume.GetAABMin()));
		autoConfig.falloff = 3.3f;
	}
	config = &autoConfig;

	#pragma omp parallel for
	for (int i = 0; i < bitmap.width; i++)
		for (int j = 0; j < bitmap.height; j++)
			for (int k = 0; k < bitmap.depth; k++)
			{
				glm::vec3 centerOfVoxel = voxelVolume.offset + glm::vec3(
					voxelVolume.voxelSize * (0.5f + (float) i),
					voxelVolume.voxelSize * (0.5f + (float) j),
					voxelVolume.voxelSize * (0.5f + (float) k));

				std::vector<std::pair<bool, float>> rayResults(config->rayCount);
				for (int i = 0; i < config->rayCount; i++)
				{
					glm::vec3 rayDir = Random::UnitVec3();
					glm::vec3 rayOrigin = centerOfVoxel + (rayDir * config->rayOriginOffset);

					float distance = config->rayDistance;
					bool didHit = voxelVolume.CastRay(rayOrigin, rayDir, false, &distance) != nullptr;
					if (distance > config->rayDistance)
						distance = config->rayDistance;
					if (config->bottomPlane)
						HitBottomPlane(rayOrigin, rayDir, voxelVolume.GetAABMin().y, config->rayDistance, didHit, distance);
					rayResults[i] = { didHit, distance };
				}
				float ao = ComputeOcclusion(rayResults, config->rayDistance, config->falloff);
				uint8_t aou8 = (uint8_t) (ao * 255.0f);
				bitmap.SetPixel({i, j, k}, &aou8);
			}

	/* Voxels only blend with neighbors on the same side of the surface */
	DenoiseBitmap(bitmap, config->denoisePasses, config->denoiseWeight, [&](const glm::uvec3& a, const glm::uvec3& b)
	{
		return (voxelVolume.GetVoxel(a) != nullptr) == (voxelVolume.GetVoxel(b) != nullptr);
	});

	FillSolidVoxels(voxelVolume, bitmap);
}

void sf::AmbientOcclusion::FillSolidVoxels(const VoxelVolumeData& voxelVolume, Bitmap& bitmap)
{
	assert(bitmap.dataType == DataType::u8);
	assert(bitmap.channelCount == 1);
	glm::ivec3 size(bitmap.width, bitmap.height, bitmap.depth);
	auto indexOf = [&](const glm::ivec3& voxel) { return (size_t) voxel.x + (size_t) size.x * ((size_t) voxel.y + (size_t) size.y * (size_t) voxel.z); };

	std::vector<bool> filled((size_t) size.x * size.y * size.z);
	std::vector<glm::ivec3> pending;
	for (int z = 0; z < size.z; z++)
		for (int y = 0; y < size.y; y++)
			for (int x = 0; x < size.x; x++)
			{
				glm::ivec3 voxel(x, y, z);
				filled[indexOf(voxel)] = voxelVolume.GetVoxel(glm::uvec3(voxel)) == nullptr;
				if (!filled[indexOf(voxel)])
					pending.push_back(voxel);
			}

	/* Each pass goes one voxel deeper, and only reads what earlier passes filled so the order of the voxels doesn't matter */
	while (!pending.empty())
	{
		std::vector<std::pair<glm::ivec3, uint8_t>> results;
		std::vector<glm::ivec3> stillPending;
		for (const glm::ivec3& voxel : pending)
		{
			uint32_t sum = 0;
			uint32_t count = 0;
			glm::ivec3 from = glm::max(voxel - 1, glm::ivec3(0));
			glm::ivec3 to = glm::min(voxel + 1, size - 1);
			for (int z = from.z; z <= to.z; z++)
				for (int y = from.y; y <= to.y; y++)
					for (int x = from.x; x <= to.x; x++)
					{
						if (filled[indexOf({ x, y, z })])
						{
							sum += *bitmap.AccessPixel(glm::uvec3(x, y, z));
							count++;
						}
					}
			if (count > 0)
				results.push_back({ voxel, (uint8_t) (sum / count) });
			else
				stillPending.push_back(voxel);
		}
		/* There are no open voxels to fill from */
		if (results.empty())
			break;
		for (const std::pair<glm::ivec3, uint8_t>& result : results)
		{
			*bitmap.AccessPixel(glm::uvec3(result.first)) = result.second;
			filled[indexOf(result.first)] = true;
		}
		pending = stillPending;
	}
}

void sf::AmbientOcclusion::DenoiseBitmap(Bitmap& bitmap, int passes, float weight, const std::function<bool(const glm::uvec3&, const glm::uvec3&)>& canBlend)
{
	assert(bitmap.dataType == DataType::u8);
	assert(bitmap.channelCount == 1);
	glm::uvec3 size(bitmap.width, bitmap.height, bitmap.depth);
	for (int pass = 0; pass < passes; pass++)
	{
		for (uint32_t z = 0; z < size.z; z++)
			for (uint32_t y = 0; y < size.y; y++)
				for (uint32_t x = 0; x < size.x; x++)
				{
					glm::uvec3 pixel(x, y, z);
					float sum = (float) *bitmap.AccessPixel(pixel);
					uint32_t count = 1;
					for (int axis = 0; axis < 3; axis++)
					{
						glm::uvec3 neighbors[2] = { pixel, pixel };
						neighbors[0][axis]--;
						neighbors[1][axis]++;
						bool inside[2] = { pixel[axis] > 0, pixel[axis] < size[axis] - 1 };
						for (int n = 0; n < 2; n++)
						{
							if (inside[n] && (canBlend == nullptr || canBlend(pixel, neighbors[n])))
							{
								sum += (float) *bitmap.AccessPixel(neighbors[n]);
								count++;
							}
						}
					}
					float average = sum / (float) count;
					*bitmap.AccessPixel(pixel) = (uint8_t) glm::mix((float) *bitmap.AccessPixel(pixel), average, weight);
				}
	}
}
