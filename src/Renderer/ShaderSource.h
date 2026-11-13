#pragma once

#include <string>

#include <Material.h>
#include <BufferLayout.h>

namespace sf::ShaderSource
{
	void ResolveIncludes(std::string& shaderSource);
	std::string GenerateVertexAttributeShaderHeader(Buffer::Layout vertexBufferLayout, bool isVertexShader = true);
	/* descriptorSet < 0 omits the set qualifier (OpenGL) */
	std::string GenerateBufferShaderHeader(const Material& material, int descriptorSet = -1);
}
