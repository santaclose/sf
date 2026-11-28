#pragma once

#include <vector>
#include <cstdint>

#include <BufferLayout.h>
#include <MeshData.h>
#include <SkeletonData.h>

namespace sf::ImportCommon {

	/* Runs the meshoptimizer pipeline (https://meshoptimizer.org/) in order: indexing, vertex cache optimization, vertex fetch optimization, and index filtering. */
	void OptimizeMesh(Buffer::Layout vertexLayout, uint8_t*& vertexBuffer, uint32_t& vertexCount, std::vector<uint32_t>& indices, std::vector<uint32_t>& pieces);

	/* Removes bones the mesh doesn't use, see the comments inside for which unused bones are merged into their children */
	void RemoveUnusedBones(MeshData& mesh, SkeletonData& skeleton);
}
