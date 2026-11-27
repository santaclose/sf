#pragma once

#include <vector>
#include <cstdint>

#include <BufferLayout.h>

namespace sf::ImportCommon {

	/* Runs the meshoptimizer pipeline (https://meshoptimizer.org/) in order: indexing, vertex cache optimization, vertex fetch optimization, and index filtering. */
	void OptimizeMesh(Buffer::Layout vertexLayout, uint8_t*& vertexBuffer, uint32_t& vertexCount, std::vector<uint32_t>& indices, std::vector<uint32_t>& pieces);
}
