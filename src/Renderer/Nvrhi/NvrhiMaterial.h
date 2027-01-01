#pragma once

#include <map>
#include <vector>
#include <string>
#include <unordered_map>
#include <nvrhi/nvrhi.h>

#include <Material.h>
#include <BufferLayout.h>
#include <Renderer/Nvrhi/NvrhiShader.h>

namespace sf
{
	/* Render targets contained in the one being drawn are masked out with the stencil buffer */
	enum class NvrhiStencilMode : uint8_t
	{
		None,
		SkipMasked, // only draws where the stencil is 0
		WriteMask   // sets the stencil to 1 without writing color or depth
	};

	struct NvrhiMaterialResources
	{
		nvrhi::ISampler* sampler;
		nvrhi::ISampler* rendererSampler; // for rendererTextures, clamps like the OpenGL environment textures
		nvrhi::ITexture* blackTextures[4]; // indexed by Renderer::Nvrhi::TextureDimension
		const std::vector<nvrhi::ITexture*>* rendererTextures; // indexed by RendererUniformData, entries can be null
		std::unordered_map<const Bitmap*, nvrhi::TextureHandle>* bitmapTextures; // of every material, bitmaps that aren't there yet are uploaded to it
	};

	struct NvrhiMaterial
	{
	private:
		const Material* material = nullptr;
		ShaderVariant variant;
		Renderer::Nvrhi::ShaderProgram program;
		nvrhi::InputLayoutHandle inputLayout;
		nvrhi::BindingLayoutHandle materialLayout;
		nvrhi::BindingLayoutHandle bufferLayout;
		nvrhi::BufferHandle uniformBuffer;
		std::vector<uint8_t> uniformData;
		std::vector<uint8_t> uploadedUniformData;
		uint64_t uploadFrameIndex = 0;
		std::unordered_map<std::string, nvrhi::ITexture*> lastBoundTextures;
		std::vector<nvrhi::BufferHandle> buffers;
		nvrhi::BindingSetHandle bufferBindingSet;
		/* Particle systems bind their own buffer after the material's, so they get a buffer binding set each */
		bool usesParticleBuffer = false;
		std::unordered_map<nvrhi::IBuffer*, nvrhi::BindingSetHandle> particleBufferBindingSets;
		std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> pipelines;
		std::unordered_map<uint64_t, nvrhi::MeshletPipelineHandle> meshletPipelines;
		std::map<std::vector<nvrhi::ITexture*>, nvrhi::BindingSetHandle> bindingSets;

		void BindUniform(const std::string& name, const Uniform& unif, std::unordered_map<const Bitmap*, nvrhi::TextureHandle>& bitmapTextures,
			std::unordered_map<std::string, nvrhi::ITexture*>& boundTextures);
		nvrhi::RenderState CreateRenderState(const nvrhi::FramebufferInfo& framebufferInfo, bool depthTest, bool depthWrite,
			nvrhi::ComparisonFunc depthFunc, NvrhiStencilMode stencilMode) const;
		nvrhi::BindingLayoutVector GetBindingLayouts(nvrhi::IBindingLayout* rendererLayout) const;

	public:
		bool Create(const Material* material, const ShaderVariant& variant);
		void Delete();

		nvrhi::IGraphicsPipeline* GetPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
			nvrhi::PrimitiveType primitiveType = nvrhi::PrimitiveType::TriangleList, bool depthTest = true, bool depthWrite = true,
			nvrhi::ComparisonFunc depthFunc = nvrhi::ComparisonFunc::Less, NvrhiStencilMode stencilMode = NvrhiStencilMode::None);
		/* For materials using a mesh shader */
		nvrhi::IMeshletPipeline* GetMeshletPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
			NvrhiStencilMode stencilMode = NvrhiStencilMode::None);
		void SetUniform(const std::string& name, const float* values, uint32_t valueCount = 1);
		void SetUniform(const std::string& name, const int32_t* values, uint32_t valueCount = 1);
		/* Uploads the uniform block and appends the material descriptor sets, particleBuffer is required if created with a particle buffer layout,
		impostorUniforms are the ones from PieceDraw */
		void Bind(nvrhi::BindingSetVector& bindings, const NvrhiMaterialResources& resources, const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr,
			nvrhi::IBuffer* particleBuffer = nullptr, const std::unordered_map<std::string, Uniform>* impostorUniforms = nullptr);
		/* Drops the binding set holding the particle buffer, so the buffer can be freed */
		void ReleaseParticleBuffer(nvrhi::IBuffer* particleBuffer);
		/* Drops the binding sets holding the texture of a bitmap, so it can be freed */
		void ReleaseTexture(nvrhi::ITexture* texture);
		void UpdateBufferData(uint32_t bufferIndex, uint32_t location = ~0, uint32_t size = ~0);
		/* Cached binding sets keep their textures alive, called when renderer textures are replaced */
		void ClearBindingSets();
	};
}
