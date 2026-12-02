#pragma once

#include <string>

#include <Material.h>
#include <BufferLayout.h>

namespace sf::ShaderSource
{
	void ResolveIncludes(std::string& shaderSource);
	std::string GenerateVertexAttributeShaderHeader(Buffer::Layout vertexBufferLayout, bool isVertexShader = true);

	/* Declares the material's buffers, then a PARTICLES buffer at the next binding if particleBufferLayout isn't empty.
	descriptorSet < 0 omits the set qualifier (OpenGL) */
	std::string GenerateBufferShaderHeader(const Material& material, Buffer::Layout particleBufferLayout = 0u, int descriptorSet = -1);
}
