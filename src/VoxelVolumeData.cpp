#include "VoxelVolumeData.h"

#include <Geometry/Geometry.h>
#include <Math.hpp>

#include <algorithm>

void sf::VoxelVolumeData::BuildEmpty(const glm::uvec3& voxelCountPerAxis, Buffer::Layout voxelBufferLayout, float voxelSize, const glm::vec3& offset)
{
	this->voxelBufferLayout = voxelBufferLayout;
	this->voxelSize = voxelSize;
	this->offset = offset;
	this->voxelCountPerAxis = voxelCountPerAxis;
}

void sf::VoxelVolumeData::BuildFromMesh(const MeshData& mesh, float voxelSize, Buffer::Layout voxelBufferLayout, uint32_t marginVoxelCount)
{
	float voxelDiag = glm::sqrt(voxelSize * voxelSize * 3);
	float voxelBoundingSphereRadius = voxelDiag / 2.0f;

	this->voxelBufferLayout = voxelBufferLayout;
	const Buffer::LayoutInfo& layout = voxelBufferLayout.GetInfo();

	DataType positionDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	assert(positionDataType == DataType::vec3f32);
	assert(mesh.vertexCount > 0);
	assert(voxelSize > 0.0f);

	this->voxelSize = voxelSize;

	// compute mesh AAB
	glm::vec3 minP = *mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0);
	glm::vec3 maxP = minP;
	for (int i = 1; i < mesh.vertexCount; i++)
	{
		const glm::vec3* posPtr = mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);
		minP.x = glm::min(minP.x, posPtr->x);
		minP.y = glm::min(minP.y, posPtr->y);
		minP.z = glm::min(minP.z, posPtr->z);
		maxP.x = glm::max(maxP.x, posPtr->x);
		maxP.y = glm::max(maxP.y, posPtr->y);
		maxP.z = glm::max(maxP.z, posPtr->z);
	}

	this->offset = minP - glm::vec3(voxelDiag * marginVoxelCount);

	voxelCountPerAxis = {
		(uint32_t)glm::ceil((maxP.x - minP.x) / voxelSize) + marginVoxelCount * 2,
		(uint32_t)glm::ceil((maxP.y - minP.y) / voxelSize) + marginVoxelCount * 2,
		(uint32_t)glm::ceil((maxP.z - minP.z) / voxelSize) + marginVoxelCount * 2
	};

	// voxelize
	std::unordered_map<uint32_t, uint32_t> voxelCollisions;
	for (int indexI = 0; indexI < mesh.indexCount; indexI += 3)
	{
		uint32_t indexA = mesh.indexBuffer[indexI + 0];
		uint32_t indexB = mesh.indexBuffer[indexI + 1];
		uint32_t indexC = mesh.indexBuffer[indexI + 2];

		const glm::vec3* posPtrA = mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, indexA);
		const glm::vec3* posPtrB = mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, indexB);
		const glm::vec3* posPtrC = mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, indexC);
		glm::vec3 triNormal = glm::cross(
			*posPtrB - *posPtrA,
			*posPtrC - *posPtrA);

		glm::vec3 trianglebbmin = glm::min(glm::min(*posPtrA, *posPtrB), *posPtrC);
		glm::vec3 trianglebbmax = glm::max(glm::max(*posPtrA, *posPtrB), *posPtrC);
		glm::uvec3 minVoxelCoords = {
			glm::clamp((int)((trianglebbmin.x - this->offset.x) / voxelSize), 0, (int)(voxelCountPerAxis.x - 1)),
			glm::clamp((int)((trianglebbmin.y - this->offset.y) / voxelSize), 0, (int)(voxelCountPerAxis.y - 1)),
			glm::clamp((int)((trianglebbmin.z - this->offset.z) / voxelSize), 0, (int)(voxelCountPerAxis.z - 1))
		};
		glm::uvec3 maxVoxelCoords = {
			glm::clamp((int)((trianglebbmax.x - this->offset.x) / voxelSize) + 1, 0, (int)(voxelCountPerAxis.x - 1)),
			glm::clamp((int)((trianglebbmax.y - this->offset.y) / voxelSize) + 1, 0, (int)(voxelCountPerAxis.y - 1)),
			glm::clamp((int)((trianglebbmax.z - this->offset.z) / voxelSize) + 1, 0, (int)(voxelCountPerAxis.z - 1))
		};

		glm::uvec3 currentVoxel;
		for (currentVoxel.x = minVoxelCoords.x; currentVoxel.x < maxVoxelCoords.x; currentVoxel.x++)
			for (currentVoxel.y = minVoxelCoords.y; currentVoxel.y < maxVoxelCoords.y; currentVoxel.y++)
				for (currentVoxel.z = minVoxelCoords.z; currentVoxel.z < maxVoxelCoords.z; currentVoxel.z++)
				{
					glm::vec3 currentVoxelMin = offset + glm::vec3(currentVoxel) * voxelSize;
					glm::vec3 currentVoxelMax = currentVoxelMin + glm::vec3(voxelSize, voxelSize, voxelSize);
					glm::vec3 currentVoxelCenter = (currentVoxelMin + currentVoxelMax) / 2.0f;

					/* Approximate intersection using voxel bounding sphere */
					glm::vec3 voxelCenterOnTriangle = Geometry::ClosestPointPointTriangle(currentVoxelCenter, *posPtrA, *posPtrB, *posPtrC);
					bool shouldFill = glm::distance2(voxelCenterOnTriangle, currentVoxelCenter) < voxelBoundingSphereRadius * voxelBoundingSphereRadius;

					if (!shouldFill)
						continue;

					bool voxelExists = !CreateVoxel(currentVoxel);
					if (voxelBufferLayout == 0u)
						continue;
					if (voxelExists)
					{
						uint32_t existingVoxel = map[currentVoxel];
						if (voxelCollisions.find(existingVoxel) == voxelCollisions.end())
							voxelCollisions[existingVoxel] = 2;
						else
							voxelCollisions[existingVoxel]++;
					}
					for (const auto& [component, componentInfo] : layout.components)
					{
						if (component == Buffer::Component::Position)
						{
							glm::vec3* voxelPosPointer = AccessVoxelComponent<glm::vec3>(Buffer::Component::Position, currentVoxel);
							if (voxelPosPointer != nullptr)
								*voxelPosPointer = currentVoxelCenter;
							continue;
						}

						/* Source mesh doesn't have this component */
						if (mesh.vertexBufferLayout.GetComponentInfo(component) == nullptr)
							continue;

						/* We only support copying these */
						if (component != Buffer::Component::Normal &&
							component != Buffer::Component::Color &&
							component != Buffer::Component::UV)
							continue;

						glm::vec2 toBlendVec2[3];
						glm::vec3 toBlendVec3[3];
						glm::vec2 blendVec2Out;
						glm::vec3 blendVec3Out;
						glm::vec3 barycentricCoords = Geometry::Barycentric(voxelCenterOnTriangle, *posPtrA, *posPtrB, *posPtrC);

						switch (componentInfo.dataType)
						{
							case DataType::vec2f32:
								toBlendVec2[0] = *mesh.ReadVertexComponent<glm::vec2>(component, indexA);
								toBlendVec2[1] = *mesh.ReadVertexComponent<glm::vec2>(component, indexB);
								toBlendVec2[2] = *mesh.ReadVertexComponent<glm::vec2>(component, indexC);
								Math::WeightedBlend(toBlendVec2, &barycentricCoords.x, 3, blendVec2Out);
								*AccessVoxelComponent<glm::vec2>(component, currentVoxel) += blendVec2Out;
								break;
							case DataType::vec3f32:
								toBlendVec3[0] = *mesh.ReadVertexComponent<glm::vec3>(component, indexA);
								toBlendVec3[1] = *mesh.ReadVertexComponent<glm::vec3>(component, indexB);
								toBlendVec3[2] = *mesh.ReadVertexComponent<glm::vec3>(component, indexC);
								Math::WeightedBlend(toBlendVec3, &barycentricCoords.x, 3, blendVec3Out);
								*AccessVoxelComponent<glm::vec3>(component, currentVoxel) += blendVec3Out;
								break;
						}
					}
				}
	}

	for (const auto& pair : voxelCollisions)
	{
		for (const auto& [component, componentInfo] : layout.components)
		{
			if (component == Buffer::Component::Position)
				continue;
			switch (componentInfo.dataType)
			{
				case DataType::vec2f32:
					*(voxelBufferLayout.Access<glm::vec2>(voxelBuffer.data(), component, pair.first)) /= (float) pair.second;
					break;
				case DataType::vec3f32:
					if (component == Buffer::Component::Normal)
					{
						glm::vec3& temp = *(voxelBufferLayout.Access<glm::vec3>(voxelBuffer.data(), component, pair.first));
						temp = glm::normalize(temp);
					}
					else
						*(voxelBufferLayout.Access<glm::vec3>(voxelBuffer.data(), component, pair.first)) /= (float) pair.second;
					break;
			}
		}
	}
}

void sf::VoxelVolumeData::InsideOfMeshToBitmap(const MeshData& mesh, uint32_t resolutionScale, Bitmap& bitmap) const
{
	glm::ivec3 size(voxelCountPerAxis * resolutionScale);
	float scaledVoxelSize = voxelSize / (float) resolutionScale;
	bitmap.Destroy();
	uint8_t outside = 0;
	bitmap.CreateSolid(DataType::u8, 1, size.x, size.y, size.z, &outside);

	/* Rays from each center count the triangles they cross, 1 going out of the mesh and -1 going in, until the count is above 0,
	which means the center is inside. Counting works where parts of the mesh overlap, and stopping there ignores what's farther,
	like a ground floor with no bottom. Both directions along any axis have to agree, one axis is enough because meshes
	can have open sides, like a floor that ends at the walls */
	for (int axis = 0; axis < 3; axis++)
	{
		int u = (axis + 1) % 3;
		int v = (axis + 2) % 3;
		std::vector<std::vector<std::pair<float, int>>> crossings((size_t) size[u] * size[v]);
		/* Keeps the rays off the edges shared by two triangles, which would count twice */
		glm::dvec2 nudge(0.00137, 0.00211);
		for (uint32_t i = 0; i < mesh.indexCount; i += 3)
		{
			glm::vec3 p[3];
			for (int j = 0; j < 3; j++)
				p[j] = (*mesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, mesh.indexBuffer[i + j]) - offset) / scaledVoxelSize;
			glm::dvec2 a(p[0][u], p[0][v]), b(p[1][u], p[1][v]), c(p[2][u], p[2][v]);
			double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
			if (glm::abs(area) < 1e-9)
				continue;
			glm::ivec2 from = glm::max(glm::ivec2(glm::floor(glm::min(glm::min(a, b), c) - 0.5)), glm::ivec2(0));
			glm::ivec2 to = glm::min(glm::ivec2(glm::ceil(glm::max(glm::max(a, b), c))), glm::ivec2(size[u], size[v]) - 1);
			for (int y = from.y; y <= to.y; y++)
				for (int x = from.x; x <= to.x; x++)
				{
					glm::dvec2 q = glm::dvec2(x, y) + 0.5 + nudge;
					double wa = ((b.x - q.x) * (c.y - q.y) - (b.y - q.y) * (c.x - q.x)) / area;
					double wb = ((c.x - q.x) * (a.y - q.y) - (c.y - q.y) * (a.x - q.x)) / area;
					double wc = 1.0 - wa - wb;
					if (wa < 0.0 || wb < 0.0 || wc < 0.0)
						continue;
					float height = (float) (wa * p[0][axis] + wb * p[1][axis] + wc * p[2][axis]);
					crossings[(size_t) y * size[u] + x].push_back({ height, area > 0.0 ? 1 : -1 });
				}
		}
		for (int y = 0; y < size[v]; y++)
			for (int x = 0; x < size[u]; x++)
			{
				std::vector<std::pair<float, int>>& line = crossings[(size_t) y * size[u] + x];
				std::sort(line.begin(), line.end());
				for (int h = 0; h < size[axis]; h++)
				{
					int next = 0;
					while (next < (int) line.size() && line[next].first <= (float) h + 0.5f)
						next++;
					int up = 0;
					for (int i = next; i < (int) line.size() && up <= 0; i++)
						up += line[i].second;
					int down = 0;
					for (int i = next - 1; i >= 0 && down <= 0; i--)
						down -= line[i].second;
					if (up > 0 && down > 0)
					{
						glm::uvec3 voxel;
						voxel[axis] = h;
						voxel[u] = x;
						voxel[v] = y;
						*bitmap.AccessPixel(voxel) = 255;
					}
				}
			}
	}
}

void sf::VoxelVolumeData::FillInsideOfMesh(const MeshData& mesh)
{
	Bitmap inside;
	InsideOfMeshToBitmap(mesh, 1, inside);
	glm::uvec3 voxel;
	for (voxel.z = 0; voxel.z < voxelCountPerAxis.z; voxel.z++)
		for (voxel.y = 0; voxel.y < voxelCountPerAxis.y; voxel.y++)
			for (voxel.x = 0; voxel.x < voxelCountPerAxis.x; voxel.x++)
				if (*inside.AccessPixel(voxel) > 0)
					CreateVoxel(voxel);
	inside.Destroy();
}

// https://www.researchgate.net/publication/2611491_A_Fast_Voxel_Traversal_Algorithm_for_Ray_Tracing
void* sf::VoxelVolumeData::CastRay(const glm::vec3& origin, const glm::vec3& direction, bool avoidEarlyCollision, float* out_t) const
{
	glm::vec3 dir = glm::normalize(direction);
	if (dir.x == 0.0f) dir.x = 0.00000001f;
	if (dir.y == 0.0f) dir.y = 0.00000001f;
	if (dir.z == 0.0f) dir.z = 0.00000001f;

	glm::ivec3 step = {
		dir.x > 0.0f ? 1 : -1,
		dir.y > 0.0f ? 1 : -1,
		dir.z > 0.0f ? 1 : -1
	};

	glm::vec3 bbmin = GetAABMin();
	glm::vec3 bbmax = GetAABMax();

	glm::uvec3 currentVoxel;
	Geometry::RayHit rh;
	if (!Geometry::IntersectRayAAB(origin, dir, bbmin, bbmax, &rh))
		return nullptr;

	/* Origin was inside aab */
	if (rh.distance == 0.0f)
	{
		currentVoxel = {
			(origin.x - bbmin.x) / voxelSize,
			(origin.y - bbmin.y) / voxelSize,
			(origin.z - bbmin.z) / voxelSize };
	}
	else
	{
		/* Move origin to bounding box */
		currentVoxel = {
			(rh.point.x - bbmin.x) / voxelSize,
			(rh.point.y - bbmin.y) / voxelSize,
			(rh.point.z - bbmin.z) / voxelSize
		};
		if (currentVoxel.x < 0) currentVoxel.x = 0;
		if (currentVoxel.x > voxelCountPerAxis.x - 1) currentVoxel.x = voxelCountPerAxis.x - 1;
		if (currentVoxel.y < 0) currentVoxel.y = 0;
		if (currentVoxel.y > voxelCountPerAxis.y - 1) currentVoxel.y = voxelCountPerAxis.y - 1;
		if (currentVoxel.z < 0) currentVoxel.z = 0;
		if (currentVoxel.z > voxelCountPerAxis.z - 1) currentVoxel.z = voxelCountPerAxis.z - 1;
	}

	glm::vec3 currentVoxelCenter = GetVoxelCenterLocation(currentVoxel);
	glm::vec3 nextBoundaries = {
		currentVoxelCenter.x + (step.x * voxelSize / 2.0f),
		currentVoxelCenter.y + (step.y * voxelSize / 2.0f),
		currentVoxelCenter.z + (step.z * voxelSize / 2.0f)
	};

	glm::vec3 tMax = {
		(nextBoundaries.x - origin.x) / dir.x,
		(nextBoundaries.y - origin.y) / dir.y,
		(nextBoundaries.z - origin.z) / dir.z,
	};

	glm::vec3 tDelta{
		voxelSize / dir.x,
		voxelSize / dir.y,
		voxelSize / dir.z
	};

	bool inAir = !avoidEarlyCollision;
	while (true)
	{
		if (tMax.x < tMax.y)
		{
			if (tMax.x < tMax.z)
			{
				currentVoxel.x = currentVoxel.x + step.x;
				if (currentVoxel.x > voxelCountPerAxis.x - 1) return nullptr;
				tMax.x = tMax.x + glm::abs(tDelta.x);
			}
			else
			{
				currentVoxel.z = currentVoxel.z + step.z;
				if (currentVoxel.z > voxelCountPerAxis.z - 1) return nullptr;
				tMax.z = tMax.z + glm::abs(tDelta.z);
			}
		}
		else
		{
			if (tMax.y < tMax.z)
			{
				currentVoxel.y = currentVoxel.y + step.y;
				if (currentVoxel.y > voxelCountPerAxis.y - 1) return nullptr;
				tMax.y = tMax.y + glm::abs(tDelta.y);
			}
			else
			{
				currentVoxel.z = currentVoxel.z + step.z;
				if (currentVoxel.z > voxelCountPerAxis.z - 1) return nullptr;
				tMax.z = tMax.z + glm::abs(tDelta.z);
			}
		}
		if (!GetVoxel(currentVoxel) && !inAir)
			inAir = true;

		if (GetVoxel(currentVoxel) && inAir)
		{
			if (out_t != nullptr)
				*out_t = glm::distance(GetVoxelCenterLocation(currentVoxel), origin);
			return GetVoxel(currentVoxel);
		}
	}
}