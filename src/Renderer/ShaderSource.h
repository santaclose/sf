#pragma once

#include <string>

#include <Material.h>
#include <BufferLayout.h>
#include <Renderer/Backend.h>

namespace sf::ShaderSource
{
	void ResolveIncludes(std::string& shaderSource);
	std::string GenerateVertexAttributeShaderHeader(Buffer::Layout vertexBufferLayout, bool isVertexShader = true);

	/* Declares the material's buffers, then a PARTICLES buffer at the next binding if particleBufferLayout isn't empty.
	descriptorSet < 0 omits the set qualifier (OpenGL) */
	std::string GenerateBufferShaderHeader(const Material& material, Buffer::Layout particleBufferLayout = 0u, int descriptorSet = -1);

	/* Without the .glsl extension, impostors use the engine's own shaders */
	std::string GetVertShaderFilePath(const Material& material, Renderer::ShaderPart part);
	std::string GetFragShaderFilePath(const Material& material, Renderer::ShaderPart part);

	/* Handles ImpostorBake and ImpostorDraw, see Material::fragShaderFilePath. Goes before ResolveIncludes and the version header.
	fragShaderSource is GetFragShaderFilePath's, for impostors the material's fragment shader is added before it.
	Without the functions the whole shader is baked and impostors get an empty ImpostorDraw */
	std::string ResolveImpostorSplit(const Material& material, Renderer::ShaderPart part, const std::string& fragShaderSource);
}
