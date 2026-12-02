#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <nvrhi/nvrhi.h>

#include <Material.h>
#include <BufferLayout.h>

namespace sf::Renderer::Nvrhi
{
	/* Descriptor sets used by material shaders */
	constexpr uint32_t RendererDescriptorSet = 0;       // binding 0: SharedGpuData, binding 1: skinning matrices
	constexpr uint32_t MaterialDescriptorSet = 1;       // binding 0: loose uniforms, then a texture and a sampler per sampler uniform
	constexpr uint32_t MaterialBufferDescriptorSet = 2; // binding i: Material::buffers[i], then the particle buffer for particle systems

	enum class TextureDimension
	{
		Texture2D, Texture3D, TextureCube, Texture2DArray
	};

	struct ShaderUniform
	{
		uint32_t offset;
		uint32_t glType; // GL type enum as reported by glslang reflection
	};

	struct ShaderTexture
	{
		std::string name;
		TextureDimension dimension;
		uint32_t textureBinding;
		uint32_t samplerBinding;
	};

	struct ShaderProgram
	{
		nvrhi::ShaderHandle vertex;
		nvrhi::ShaderHandle tessControl;
		nvrhi::ShaderHandle tessEvaluation;
		nvrhi::ShaderHandle fragment;
		nvrhi::ShaderHandle mesh; // replaces the vertex and tessellation stages when set

		/* Loose uniforms are packed by glslang into a uniform block at MaterialDescriptorSet binding 0 */
		uint32_t uniformBlockSize = 0;
		std::vector<uint8_t> uniformDefaults; // initial block contents from the GLSL initializers
		std::unordered_map<std::string, ShaderUniform> uniforms;
		std::vector<ShaderTexture> textures;
	};

	void InitializeShaderCompiler();
	void TerminateShaderCompiler();

	/* Builds a material program from the same GLSL files the OpenGL backend uses,
	a non empty particleBufferLayout declares the PARTICLES buffer after the material's buffers */
	bool CreateProgram(const Material& material, Buffer::Layout vertexBufferLayout, Buffer::Layout particleBufferLayout, ShaderProgram& programOut);

	/* Compiles a single self-contained Vulkan GLSL stage */
	nvrhi::ShaderHandle CreateShader(nvrhi::ShaderType type, const std::string& source, const char* debugName);

	/* Writes a value into a uniform block, converting it to the type declared in the shader */
	void WriteUniform(uint8_t* block, const ShaderUniform& uniform, const float* values, uint32_t valueCount);
	void WriteUniform(uint8_t* block, const ShaderUniform& uniform, const int32_t* values, uint32_t valueCount);
}
