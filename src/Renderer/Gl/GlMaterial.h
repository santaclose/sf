#pragma once

#include <vector>
#include <string>

#include <Material.h>

#include <Renderer/Gl/GlShader.h>
#include <Renderer/Gl/GlTexture.h>

namespace sf {

	struct GlMaterial
	{
		GlShader* shader = nullptr;
	private:
		const Material* material = nullptr;
		std::unordered_map<const void*, GlTexture*> textures;
		std::unordered_map<const void*, uint32_t> ssbos;

	public:
		void Create(const Material* material, Buffer::Layout vertexBufferLayout, Buffer::Layout particleBufferLayout = 0u);
		void Delete();
		void Bind(const std::vector<void*>& rendererUniformVector, const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr);
		void UpdateBufferData(uint32_t bufferIndex, uint32_t location = ~0, uint32_t size = ~0);
	};
}