#include "AmbientOcclusion.h"

#include <Random.h>
#include <Geometry/Geometry.h>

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

	VertexAmbientOcclusionBakerConfig autoConfig;
	if (config == nullptr)
	{
		if (voxelVolume != nullptr)
		{
			glm::vec3 volumeSize = glm::vec3(voxelVolume->voxelCountPerAxis) * voxelVolume->voxelSize;
			autoConfig.rayDistance = volumeSize.length();
		}
		else
		{
			glm::vec3 minvpos, maxvpos;
			minvpos = maxvpos = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0);
			for (int i = 1; i < mesh.vertexCount; i++)
			{
				glm::vec3 vertexPos = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);
				minvpos.x = std::min(vertexPos.x, minvpos.x);
				minvpos.y = std::min(vertexPos.y, minvpos.y);
				minvpos.z = std::min(vertexPos.z, minvpos.z);
				maxvpos.x = std::max(vertexPos.x, maxvpos.x);
				maxvpos.y = std::max(vertexPos.y, maxvpos.y);
				maxvpos.z = std::max(vertexPos.z, maxvpos.z);
			}
			glm::vec3 cornertocorner = maxvpos - minvpos;
			autoConfig.rayDistance = cornertocorner.length();
		}
		autoConfig.falloff = autoConfig.rayDistance * 1.1f;
		config = &autoConfig;
	}

	#pragma omp parallel for
	for (int q = 0; q < mesh.vertexCount; q++)
	{
		glm::vec3 vertexPos = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, q);
		float* aoTarget = mesh.AccessVertexComponent<float>(Buffer::Component::AO, q);

		std::vector<std::pair<bool, float>> rayResults(config->rayCount);
		for (int i = 0; i < config->rayCount; i++)
		{
			glm::vec3 rayDir = Random::UnitVec3();
			if (config->onlyCastRaysUpwards && rayDir.y < 0.0f)
				rayDir.y = -rayDir.y;

			bool didHit = false;
			float distance;
			if (voxelVolume != nullptr)
			{
				didHit = voxelVolume->CastRay(vertexPos + (rayDir * config->rayOriginOffset), rayDir, true, &distance) != nullptr;
				if (distance > config->rayDistance)
					distance = config->rayDistance;
				rayResults[i] = { didHit, distance };
			}
			else
			{
				for (int j = 0; j < mesh.indexCount && !didHit; j += 3) // for each face, intersect
				{
					if (mesh.indexBuffer[j + 0] == q || mesh.indexBuffer[j + 1] == q || mesh.indexBuffer[j + 2] == q)
						continue; // current vertex belongs to this face

					Geometry::RayHit rh;
					didHit = Geometry::IntersectRayTriangle(vertexPos + (rayDir * config->rayOriginOffset), rayDir,
						*mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 0]),
						*mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 1]),
						*mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[j + 2]),
						&rh);
					if (didHit)
						distance = rh.distance;
				}
				if (distance > config->rayDistance)
					distance = config->rayDistance;
			}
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
	if (config == nullptr)
	{
		glm::vec3 volumeSize = glm::vec3(voxelVolume.voxelCountPerAxis) * voxelVolume.voxelSize;
		autoConfig.rayDistance = volumeSize.length();
		autoConfig.falloff = autoConfig.rayDistance * 1.1f;
		autoConfig.denoisePasses = 30;
		autoConfig.onlyCastRaysUpwards = true;
		config = &autoConfig;
	}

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
					if (config->onlyCastRaysUpwards && rayDir.y < 0.0f)
						rayDir.y = -rayDir.y;

					bool didHit = false;
					float distance;
					didHit = voxelVolume.CastRay(centerOfVoxel + (rayDir * config->rayOriginOffset), rayDir, false, &distance) != nullptr;
					if (distance > config->rayDistance)
						distance = config->rayDistance;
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
