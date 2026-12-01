#include "MeshProcessor.h"

#include <iostream>
#include <fstream>
#include <cstring>
#include <unordered_set>
#include <unordered_map>
#include <set>

#include <Geometry/Geometry.h>

#include <meshoptimizer.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/hash.hpp>

namespace sf {

	template<typename PDT, typename NDT>
	void ComputeNormalsT(MeshData& mesh)
	{
		// set all normals to zero
		for (uint32_t i = 0; i < mesh.vertexCount; i++)
		{
			NDT* targetPointer = mesh.AccessVertexComponent<NDT>(Buffer::Component::Normal, i);
			targetPointer->x = targetPointer->y = targetPointer->z = 0.0;
		}

		// compute normals from face vertex positions
		for (int i = 0; i < mesh.indexCount; i += 3)
		{
			NDT faceNormal;
			const PDT* a = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 0]);
			const PDT* b = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 1]);
			const PDT* c = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 2]);
			NDT ab = (*b) - (*a);
			NDT ac = (*c) - (*a);
			faceNormal = glm::normalize(glm::cross(ab, ac));
			NDT* normalA = mesh.AccessVertexComponent<NDT>(Buffer::Component::Normal, mesh.indexBuffer[i + 0]);
			NDT* normalB = mesh.AccessVertexComponent<NDT>(Buffer::Component::Normal, mesh.indexBuffer[i + 1]);
			NDT* normalC = mesh.AccessVertexComponent<NDT>(Buffer::Component::Normal, mesh.indexBuffer[i + 2]);
			*normalA += faceNormal;
			*normalB += faceNormal;
			*normalC += faceNormal;
		}

		/* Normalize */
		for (uint32_t i = 0; i < mesh.vertexCount; i++)
		{
			NDT* targetPointer = mesh.AccessVertexComponent<NDT>(Buffer::Component::Normal, i);
			*targetPointer = glm::normalize(*targetPointer);
		}
	}

	template<typename PDT, typename TDT, typename UDT>
	void ComputeTangentSpaceT(MeshData& mesh)
	{
		// set all tangents to zero
		for (uint32_t i = 0; i < mesh.vertexCount; i++)
		{
			TDT* targetPointer;
			targetPointer = mesh.AccessVertexComponent<TDT>(Buffer::Component::Tangent, i);
			targetPointer->x = targetPointer->y = targetPointer->z = 0.0;
		}

		for (uint32_t i = 0; i < mesh.indexCount; i += 3)
		{
			const PDT* ap = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 0]);
			const PDT* bp = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 1]);
			const PDT* cp = mesh.ReadVertexComponent<PDT>(Buffer::Component::Position, mesh.indexBuffer[i + 2]);
			const UDT* au = mesh.ReadVertexComponent<UDT>(Buffer::Component::UV, mesh.indexBuffer[i + 0]);
			const UDT* bu = mesh.ReadVertexComponent<UDT>(Buffer::Component::UV, mesh.indexBuffer[i + 1]);
			const UDT* cu = mesh.ReadVertexComponent<UDT>(Buffer::Component::UV, mesh.indexBuffer[i + 2]);
			TDT* at = mesh.AccessVertexComponent<TDT>(Buffer::Component::Tangent, mesh.indexBuffer[i + 0]);
			TDT* bt = mesh.AccessVertexComponent<TDT>(Buffer::Component::Tangent, mesh.indexBuffer[i + 1]);
			TDT* ct = mesh.AccessVertexComponent<TDT>(Buffer::Component::Tangent, mesh.indexBuffer[i + 2]);

			glm::dvec3 edge1 = *bp - *ap;
			glm::dvec3 edge2 = *cp - *ap;
			glm::dvec2 deltaUV1 = *bu - *au;
			glm::dvec2 deltaUV2 = *cu - *au;

			double f = 1.0f / (deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y);

			glm::dvec3 t, b;

			t.x = f * (deltaUV2.y * edge1.x - deltaUV1.y * edge2.x);
			t.y = f * (deltaUV2.y * edge1.y - deltaUV1.y * edge2.y);
			t.z = f * (deltaUV2.y * edge1.z - deltaUV1.y * edge2.z);
			t = glm::normalize(t);

			b.x = f * (-deltaUV2.x * edge1.x + deltaUV1.x * edge2.x);
			b.y = f * (-deltaUV2.x * edge1.y + deltaUV1.x * edge2.y);
			b.z = f * (-deltaUV2.x * edge1.z + deltaUV1.x * edge2.z);
			b = glm::normalize(b);

			*at += t;
			*bt += t;
			*ct += t;
		}
	}
}

void sf::MeshProcessor::ComputeNormals(MeshData& mesh)
{
	DataType positionDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	DataType normalDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Normal)->dataType;

	assert(positionDataType == DataType::vec3f32 || positionDataType == DataType::vec3f64);
	assert(normalDataType == DataType::vec3f32 || normalDataType == DataType::vec3f64);

	if (positionDataType == DataType::vec3f32)
	{
		if (normalDataType == DataType::vec3f32)
			ComputeNormalsT<glm::vec3, glm::vec3>(mesh);
		else
			ComputeNormalsT<glm::vec3, glm::dvec3>(mesh);
	}
	else
	{
		if (normalDataType == DataType::vec3f32)
			ComputeNormalsT<glm::dvec3, glm::vec3>(mesh);
		else
			ComputeNormalsT<glm::dvec3, glm::dvec3>(mesh);
	}
}

void sf::MeshProcessor::ComputeTangentSpace(MeshData& mesh)
{
	DataType positionDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	DataType uvsDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::UV)->dataType;
	DataType tangentDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Tangent)->dataType;

	assert(positionDataType == DataType::vec3f32 || positionDataType == DataType::vec3f64);
	assert(uvsDataType == DataType::vec2f32 || uvsDataType == DataType::vec2f64);
	assert(tangentDataType == DataType::vec3f32 || tangentDataType == DataType::vec3f64);

	// support doubles as well
	if (positionDataType == DataType::vec3f32)
	{
		if (tangentDataType == DataType::vec3f32)
		{
			if (uvsDataType == DataType::vec2f32)
				ComputeTangentSpaceT<glm::vec3, glm::vec3, glm::vec2>(mesh);
			else
				ComputeTangentSpaceT<glm::vec3, glm::vec3, glm::dvec2>(mesh);
		}
		else
		{
			if (uvsDataType == DataType::vec2f32)
				ComputeTangentSpaceT<glm::vec3, glm::dvec3, glm::vec2>(mesh);
			else
				ComputeTangentSpaceT<glm::vec3, glm::dvec3, glm::dvec2>(mesh);
		}
	}
	else
	{
		if (tangentDataType == DataType::vec3f32)
		{
			if (uvsDataType == DataType::vec2f32)
				ComputeTangentSpaceT<glm::dvec3, glm::vec3, glm::vec2>(mesh);
			else
				ComputeTangentSpaceT<glm::dvec3, glm::vec3, glm::dvec2>(mesh);
		}
		else
		{
			if (uvsDataType == DataType::vec2f32)
				ComputeTangentSpaceT<glm::dvec3, glm::dvec3, glm::vec2>(mesh);
			else
				ComputeTangentSpaceT<glm::dvec3, glm::dvec3, glm::dvec2>(mesh);
		}
	}
}

void sf::MeshProcessor::GenerateGrid(Buffer::Layout vertexLayout, MeshData& meshData, uint32_t sizeX, uint32_t sizeY, uint32_t texResX, uint32_t texResY, float cellSize, bool useQuads)
{
	assert(sizeX > 1u && sizeY > 1u);
	float uvAdjustX = 1.0f / texResX / 2.0f;
	float uvAdjustY = 1.0f / texResY / 2.0f;
	DataType positionDataType = vertexLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	DataType uvDataType = vertexLayout.GetComponentInfo(Buffer::Component::UV)->dataType;
	assert(positionDataType == DataType::vec3f32);
	assert(uvDataType == DataType::vec2f32);
	uint32_t indicesPerCell = useQuads ? 4u : 6u;

	uint32_t indexCount = (sizeX - 1u) * (sizeY - 1u) * indicesPerCell;
	std::vector<uint32_t> indices(indexCount);
	uint32_t vertexCount = sizeX * sizeY;
	uint8_t* vertexBuffer = new uint8_t[vertexCount * vertexLayout.GetSize()];
	uint32_t vertexCountPerPrimitive = useQuads ? 4u : 3u;

	uint32_t currentIndex = 0u;
	for (int32_t y = 0; y < sizeY; y++)
	{
		for (int32_t x = 0; x < sizeX; x++)
		{
			glm::vec3* currentVertexPos = vertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Position, y * sizeX + x);
			glm::vec2* currentVertexUV = vertexLayout.Access<glm::vec2>(vertexBuffer, Buffer::Component::UV, y * sizeX + x);
			currentVertexPos->x = (float) x * cellSize;
			currentVertexPos->z = (float) (-y) * cellSize;
			currentVertexPos->y = 0.0f;
			currentVertexUV->x = (float)x / (float)(sizeX - 1) * ((float)(texResX - 1) / (float)texResX) + uvAdjustX;
			currentVertexUV->y = (float)y / (float)(sizeY - 1) * ((float)(texResY - 1) / (float)texResY) + uvAdjustY;
			if (x > 0u && y > 0u)
			{
				assert(useQuads && currentIndex + 3u < indexCount || !useQuads && currentIndex + 5u < indexCount);
				indices[currentIndex++] = (y - 1u) * sizeX + (x - 1u);
				indices[currentIndex++] = (y - 1u) * sizeX + (x - 0u);
				indices[currentIndex++] = (y - 0u) * sizeX + (x - 0u);
				if (!useQuads)
				{
					indices[currentIndex++] = (y - 1u) * sizeX + (x - 1u);
					indices[currentIndex++] = (y - 0u) * sizeX + (x - 0u);
				}
				indices[currentIndex++] = (y - 0u) * sizeX + (x - 1u);
			}
		}
	}

	meshData.Destroy();
	meshData.Create(vertexLayout, vertexBuffer, vertexCount, indices, nullptr, vertexCountPerPrimitive);
}

void sf::MeshProcessor::Decimate(const MeshData& inputMesh, MeshData& outputMesh, float ratio, float error)
{
	assert(&inputMesh != &outputMesh);
	// Vertices must have positions
	assert(inputMesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position) != nullptr);
	assert(inputMesh.vertexCountPerPrimitive == 3);
	assert(ratio >= 0.0f && ratio <= 1.0f);

	uint32_t pieceCount = inputMesh.pieceCount;
	outputMesh.Destroy();
	outputMesh = inputMesh;
	outputMesh.usesExternalVertexBuffer = true;

	uint32_t totalIndexCount = 0;
	std::vector<std::pair<uint32_t, uint32_t*>> perPiece(pieceCount);
	const glm::vec3* firstVertexPos = inputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0);
	for (uint32_t i = 0; i < pieceCount; i++)
	{
		uint32_t pieceStart, pieceEnd;
		inputMesh.GetPieceLimits(i, pieceStart, pieceEnd);
		uint32_t pieceIndexCount = pieceEnd - pieceStart;
		uint32_t* newIndices = new uint32_t[pieceIndexCount];
		uint32_t targetIndexCount = (uint32_t(pieceIndexCount * ratio) / 3) * 3;
		uint32_t actualIndexCount = meshopt_simplify(
			newIndices,
			inputMesh.indexBuffer + pieceStart,
			pieceIndexCount,
			&(firstVertexPos->x),
			inputMesh.vertexCount,
			inputMesh.vertexBufferLayout.GetSize(),
			targetIndexCount,
			error
		);
		uint32_t* tightIndices = new uint32_t[actualIndexCount];
		memcpy(tightIndices, newIndices, sizeof(uint32_t) * actualIndexCount);
		delete[] newIndices;
		perPiece[i] = { actualIndexCount, tightIndices };
		totalIndexCount += actualIndexCount;
	}

	uint32_t pieceIndex = 0;
	uint32_t currentOffset = 0;
	uint32_t* finalIndexBuffer = new uint32_t[totalIndexCount];
	uint32_t* pieceBuffer = new uint32_t[perPiece.size()];
	for (auto& pieceInfo : perPiece)
	{
		pieceBuffer[pieceIndex] = currentOffset;
		memcpy(finalIndexBuffer + currentOffset, pieceInfo.second, sizeof(uint32_t) * pieceInfo.first);
		currentOffset += pieceInfo.first;
		delete[] pieceInfo.second;
		pieceIndex++;
	}

	outputMesh.indexCount = totalIndexCount;
	outputMesh.indexBuffer = finalIndexBuffer;
	outputMesh.pieces = pieceBuffer;
}

void sf::MeshProcessor::Remesh(const MeshData& inputMesh, MeshData& outputMesh, int resolution)
{
	static Buffer::Layout positionOnlyVertexLayout = Buffer::Layout({
		Buffer::Component::Position
	});

	const glm::vec3* firstVertexPos = inputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0);
	const unsigned int options = meshopt_RemeshSolve;

	uint32_t totalIndexCount = 0;
	uint32_t totalVertexCount = 0;
	std::vector<std::vector<uint32_t>> indices(inputMesh.pieceCount);
	std::vector<std::vector<glm::vec3>> positions(inputMesh.pieceCount);
	for (uint32_t i = 0; i < inputMesh.pieceCount; i++)
	{
		uint32_t pieceStart, pieceEnd;
		inputMesh.GetPieceLimits(i, pieceStart, pieceEnd);
		uint32_t pieceIndexCount = pieceEnd - pieceStart;

		size_t capacity = meshopt_remesh(nullptr, 0, inputMesh.indexBuffer + pieceStart, pieceIndexCount, &firstVertexPos->x, inputMesh.vertexCount, inputMesh.vertexBufferLayout.GetSize(), resolution, options);
		assert(capacity != 0);
		std::vector<float> triangles(capacity * 3 * 3);
		size_t triCount = meshopt_remesh(&triangles[0], capacity, inputMesh.indexBuffer + pieceStart, pieceIndexCount, &firstVertexPos->x, inputMesh.vertexCount, inputMesh.vertexBufferLayout.GetSize(), resolution, options);

		/* Build indexed mesh */
		std::unordered_map<glm::vec3, uint32_t> posIndexMap;
		for (uint32_t j = 0; j < triCount * 3; j++)
		{
			glm::vec3 currentVertexPos = glm::vec3(triangles[j * 3 + 0], triangles[j * 3 + 1], triangles[j * 3 + 2]);
			if (posIndexMap.find(currentVertexPos) != posIndexMap.end())
			{
				indices[i].push_back(posIndexMap[currentVertexPos]);
			}
			else
			{
				uint32_t newIndex = positions.back().size() + totalVertexCount;
				indices[i].push_back(newIndex);
				positions[i].push_back(currentVertexPos);
				posIndexMap[positions[i].back()] = newIndex;
			}
		}

		totalVertexCount += positions[i].size();
		totalIndexCount += indices[i].size();
	}

	uint32_t vertexOffset = 0;
	uint32_t indexOffset = 0;
	uint8_t* vertexBuffer = new uint8_t[totalVertexCount * sizeof(glm::vec3)];
	std::vector<uint32_t> finalIndices(totalIndexCount);
	std::vector<uint32_t> finalPieces;
	for (uint32_t i = 0; i < inputMesh.pieceCount; i++)
	{
		finalPieces.push_back(indexOffset);
		memcpy(vertexBuffer + vertexOffset * sizeof(glm::vec3), positions[i].data(), positions[i].size() * sizeof(glm::vec3));
		memcpy(finalIndices.data() + indexOffset, indices[i].data(), indices[i].size() * sizeof(uint32_t));
		vertexOffset += positions[i].size();
		indexOffset += indices[i].size();
	}

	outputMesh.Destroy();
	outputMesh.Create(positionOnlyVertexLayout, vertexBuffer, totalVertexCount, finalIndices, &finalPieces);
}

void sf::MeshProcessor::TransformMesh(MeshData& mesh, const Transform& transform)
{
	DataType positionDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	DataType normalDataType;
	DataType tangentDataType;
	bool hasNormal = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Normal) != nullptr;
	bool hasTangent = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Tangent) != nullptr;
	if (hasNormal)
		normalDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Normal)->dataType;
	if (hasTangent)
		tangentDataType = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Tangent)->dataType;

	assert(positionDataType == DataType::vec3f32);
	assert(!hasNormal || normalDataType == DataType::vec3f32);
	assert(!hasTangent || tangentDataType == DataType::vec3f32);

	for (uint32_t i = 0; i < mesh.vertexCount; i++)
	{
		{
			glm::vec3* targetPointer = mesh.AccessVertexComponent<glm::vec3>(Buffer::Component::Position, i);
			*targetPointer = transform.ApplyToPoint(*targetPointer);
		}

		if (hasNormal)
		{
			glm::vec3* targetPointer = mesh.AccessVertexComponent<glm::vec3>(Buffer::Component::Normal, i);
			*targetPointer = transform.ApplyToDirection(*targetPointer);
		}

		if (hasTangent)
		{
			glm::vec3* targetPointer = mesh.AccessVertexComponent<glm::vec3>(Buffer::Component::Tangent, i);
			*targetPointer = transform.ApplyToDirection(*targetPointer);
		}
	}
	mesh.ComputeBoundingGeometry();
}

void sf::MeshProcessor::TransformSkeleton(SkeletonData& skeleton, const Transform& transform)
{
	glm::mat4 transformMatrix = transform.ComputeMatrix();

	Transform& blt = skeleton.core.boneLocalTransforms[0];
	Transform newBlt = transform;
	newBlt.Apply(blt);
	blt = newBlt;

	for (BoneData& bd : skeleton.core.boneData)
		bd.invModelTransform.Apply(transform.Inverse());

	for (Animation::SkeletalAnimation& a : skeleton.animations)
	{
		for (Animation::Channel& c : a.channels)
		{
			/* We only need to transform the root */
			if (skeleton.GetBoneData(c.bone).parent >= 0)
			    continue;

			switch (c.path)
			{
			case Animation::Channel::PathType::TRANSLATION:
				for (glm::vec4& output : a.samplers[c.samplerIndex].outputsVec4)
				{
					glm::vec3 newTranslation = transform.ApplyToPoint(glm::vec3(output));
					output = glm::vec4(newTranslation.x, newTranslation.y, newTranslation.z, 1.0f);
				}
				break;
			case Animation::Channel::PathType::ROTATION:
				for (glm::vec4& output : a.samplers[c.samplerIndex].outputsVec4)
				{
					glm::quat newRotation = transform.rotation * glm::make_quat(glm::value_ptr(output));
					output = glm::vec4(newRotation.x, newRotation.y, newRotation.z, newRotation.w);
				}
				break;
			case Animation::Channel::PathType::SCALE:
				for (glm::vec4& output : a.samplers[c.samplerIndex].outputsVec4)
				{
					float originalScale = glm::max(glm::max(output.x, output.y), output.z);
					float newScale = transform.scale * originalScale;
					output = glm::vec4(newScale, newScale, newScale, newScale);
				}
				break;
			}
		}
	}
}

void sf::MeshProcessor::TransferVertexAttributesFromClosest(const MeshData& inputMesh, MeshData& outputMesh)
{
	assert(inputMesh.vertexBufferLayout == outputMesh.vertexBufferLayout);

	const Buffer::LayoutInfo& layout = inputMesh.vertexBufferLayout.GetInfo();
	for (int i = 0; i < outputMesh.vertexCount; i++)
	{
		const glm::vec3* outPos = outputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);
		float dis2 = std::numeric_limits<float>::max();
		int wantedIndex = 0;
		for (int j = 0; j < inputMesh.vertexCount; j++)
		{
			const glm::vec3* inPos = inputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, j);
			float currentDis2 = glm::distance2(*inPos, *outPos);
			if (currentDis2 < dis2)
			{
				dis2 = currentDis2;
				wantedIndex = j;
			}
		}

		for (const auto& [component, componentInfo] : layout.components)
		{
			if (component == Buffer::Component::Position)
				continue;
			switch (componentInfo.dataType)
			{
			case DataType::vec4u16:
				*outputMesh.AccessVertexComponent<glm::u16vec4>(component, i) = *inputMesh.ReadVertexComponent<glm::u16vec4>(component, wantedIndex);
				break;
			case DataType::vec4f32:
				*outputMesh.AccessVertexComponent<glm::vec4>(component, i) = *inputMesh.ReadVertexComponent<glm::vec4>(component, wantedIndex);
				break;
			case DataType::vec3f32:
				*outputMesh.AccessVertexComponent<glm::vec3>(component, i) = *inputMesh.ReadVertexComponent<glm::vec3>(component, wantedIndex);
				break;
			case DataType::vec2f32:
				*outputMesh.AccessVertexComponent<glm::vec2>(component, i) = *inputMesh.ReadVertexComponent<glm::vec2>(component, wantedIndex);
				break;
			case DataType::f32:
				*outputMesh.AccessVertexComponent<float>(component, i) = *inputMesh.ReadVertexComponent<float>(component, wantedIndex);
				break;
			default:
				printf("[MeshProcessor] Skipping transfer of vertex attribute: %u\n", (uint32_t) component);
				break;
			}
		}
	}
}

void sf::MeshProcessor::TransferVertexAttributesInterpolatingBlendMatrix(const MeshData& inputMesh, MeshData& outputMesh, uint32_t maxVertices)
{
	assert(inputMesh.vertexBufferLayout == outputMesh.vertexBufferLayout);

	const Buffer::LayoutInfo& layout = inputMesh.vertexBufferLayout.GetInfo();
	uint32_t vertexStride = layout.GetSize();

	#pragma omp parallel for
	for (int i = 0; i < outputMesh.vertexCount; i++)
	{
		const glm::vec3* outPos = outputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);

		std::vector<glm::vec3> closestPoints;
		std::vector<uint32_t> closestPointIndices;
		Math::ClosestPoints(*outPos, inputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, 0), inputMesh.vertexCount, 20, closestPoints, closestPointIndices, vertexStride);

		assert(closestPoints.size() == 20);
		float* blendMatrix = new float[closestPoints.size() * closestPoints.size() * closestPoints.size()];
		float* weights = new float[closestPoints.size()];
		Math::ComputePointWeightBlendMatrix3D(closestPoints.data(), closestPoints.size(), blendMatrix);
		Math::PointWeightingBlendMatrix3D(*outPos, closestPoints.data(), blendMatrix, weights, closestPoints.size(), vertexStride);
		uint8_t* tempVertices = new uint8_t[vertexStride * closestPoints.size()];
		for (int j = 0; j < closestPoints.size(); j++)
			memcpy(layout.Access(tempVertices, j), inputMesh.ReadVertex(closestPointIndices[j]), vertexStride);

		for (const auto& [component, componentInfo] : layout.components)
		{
			if (component == Buffer::Component::Position)
				continue;
			switch (componentInfo.dataType)
			{
			case DataType::vec3f32:
				Math::WeightedBlend(layout.Access<glm::vec3>(tempVertices, component, 0), weights, closestPoints.size(), *outputMesh.AccessVertexComponent<glm::vec3>(component, i), vertexStride);
				break;
			case DataType::vec2f32:
				Math::WeightedBlend(layout.Access<glm::vec2>(tempVertices, component, 0), weights, closestPoints.size(), *outputMesh.AccessVertexComponent<glm::vec2>(component, i), vertexStride);
				break;
			case DataType::f32:
				Math::WeightedBlend(layout.Access<float>(tempVertices, component, 0), weights, closestPoints.size(), *outputMesh.AccessVertexComponent<float>(component, i), vertexStride);
				break;
			default:
				printf("[MeshProcessor] Skipping transfer of vertex attribute: %u\n", (uint32_t) component);
				break;
			}
		}
		delete[] tempVertices;
		delete[] weights;
		delete[] blendMatrix;
	}

}