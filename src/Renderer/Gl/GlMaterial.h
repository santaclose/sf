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
		ShaderVariant variant;
		std::unordered_map<const void*, uint32_t> ssbos;

		/* Programs with only ImpostorBake or ImpostorDraw don't have all of the material's uniforms */
		bool SkipsUniform(const std::string& name) const;
		void BindUniform(const std::string& name, const Uniform& unif, std::unordered_map<const Bitmap*, GlTexture>& textures);

	public:
		void Create(const Material* material, const ShaderVariant& variant);
		void Delete();
		/* textures has the ones of every material, bitmaps that aren't there yet are uploaded to it.
		impostorUniforms are the ones from PieceDraw */
		void Bind(const std::vector<void*>& rendererUniformVector, std::unordered_map<const Bitmap*, GlTexture>& textures,
			const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr, const std::unordered_map<std::string, Uniform>* impostorUniforms = nullptr);
		void UpdateBufferData(uint32_t bufferIndex, uint32_t location = ~0, uint32_t size = ~0);
	};
}