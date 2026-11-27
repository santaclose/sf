#include "ImportCommon.h"

#include <cassert>
#include <glm/glm.hpp>
#include <meshoptimizer.h>

void sf::ImportCommon::OptimizeMesh(Buffer::Layout vertexLayout, uint8_t*& vertexBuffer, uint32_t& vertexCount, std::vector<uint32_t>& indices, std::vector<uint32_t>& pieces)
{
	if (vertexBuffer == nullptr || vertexCount == 0 || indices.size() == 0)
		return;
	assert(indices.size() % 3 == 0);
	const Buffer::ComponentInfo* positionInfo = vertexLayout.GetComponentInfo(Buffer::Component::Position);
	assert(positionInfo != nullptr && positionInfo->dataType == DataType::vec3f32);
	size_t vertexSize = vertexLayout.GetSize();

	/* Indexing, vertices are merged when all their bytes match, so the vertex buffer should be zero initialized */
	{
		std::vector<uint32_t> remap(vertexCount);
		size_t uniqueVertexCount = meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(), vertexBuffer, vertexCount, vertexSize);
		meshopt_remapIndexBuffer(indices.data(), indices.data(), indices.size(), remap.data());
		uint8_t* indexedVertexBuffer = new uint8_t[uniqueVertexCount * vertexSize];
		meshopt_remapVertexBuffer(indexedVertexBuffer, vertexBuffer, vertexCount, vertexSize, remap.data());
		delete[] vertexBuffer;
		vertexBuffer = indexedVertexBuffer;
		vertexCount = (uint32_t) uniqueVertexCount;
	}

	/* Each piece is a range of the index buffer, the first one always starts at 0 */
	std::vector<uint32_t> rangeStarts = pieces;
	if (rangeStarts.size() == 0 || rangeStarts[0] != 0)
		rangeStarts.insert(rangeStarts.begin(), 0);
	auto GetRangeEnd = [&](uint32_t i, size_t indexCount) { return i + 1 < rangeStarts.size() ? rangeStarts[i + 1] : (uint32_t) indexCount; };

	/* Vertex cache optimization */
	for (uint32_t i = 0; i < rangeStarts.size(); i++)
	{
		uint32_t start = rangeStarts[i];
		uint32_t end = GetRangeEnd(i, indices.size());
		meshopt_optimizeVertexCache(indices.data() + start, indices.data() + start, end - start, vertexCount);
	}

	/* Vertex fetch optimization, it also drops vertices no triangle uses */
	{
		uint8_t* fetchOptimizedVertexBuffer = new uint8_t[vertexCount * vertexSize];
		vertexCount = (uint32_t) meshopt_optimizeVertexFetch(fetchOptimizedVertexBuffer, indices.data(), indices.size(), vertexBuffer, vertexCount, vertexSize);
		delete[] vertexBuffer;
		vertexBuffer = fetchOptimizedVertexBuffer;
	}

	/* Index filtering, removes degenerate and duplicate triangles by comparing positions */
	{
		std::vector<uint32_t> unfilteredIndices = indices;
		std::vector<uint32_t> filteredRangeStarts(rangeStarts.size());
		uint32_t filteredIndexCount = 0;
		for (uint32_t i = 0; i < rangeStarts.size(); i++)
		{
			uint32_t start = rangeStarts[i];
			uint32_t end = GetRangeEnd(i, unfilteredIndices.size());
			filteredRangeStarts[i] = filteredIndexCount;
			filteredIndexCount += (uint32_t) meshopt_filterIndexBuffer(indices.data() + filteredIndexCount, unfilteredIndices.data() + start, end - start,
				vertexBuffer + positionInfo->byteOffset, vertexCount, sizeof(glm::vec3), vertexSize);
		}
		indices.resize(filteredIndexCount);

		/* Ranges keep their order, so each piece moves to where its range starts now */
		for (uint32_t& pieceStart : pieces)
			for (uint32_t i = 0; i < rangeStarts.size(); i++)
				if (rangeStarts[i] == pieceStart)
				{
					pieceStart = filteredRangeStarts[i];
					break;
				}
	}
}
