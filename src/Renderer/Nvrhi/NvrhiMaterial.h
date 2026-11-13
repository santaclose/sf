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
	};

	struct NvrhiMaterial
	{
	private:
		const Material* m_material = nullptr;
		Renderer::Nvrhi::ShaderProgram m_program;
		nvrhi::InputLayoutHandle m_inputLayout;
		nvrhi::BindingLayoutHandle m_materialLayout;
		nvrhi::BindingLayoutHandle m_bufferLayout;
		nvrhi::BufferHandle m_uniformBuffer;
		std::vector<uint8_t> m_uniformData;
		std::vector<uint8_t> m_uploadedUniformData;
		uint64_t m_uploadFrameIndex = 0;
		std::unordered_map<const void*, nvrhi::TextureHandle> m_textures;
		std::unordered_map<std::string, nvrhi::ITexture*> m_lastBoundTextures;
		std::vector<nvrhi::BufferHandle> m_buffers;
		nvrhi::BindingSetHandle m_bufferBindingSet;
		std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> m_pipelines;
		std::unordered_map<uint64_t, nvrhi::MeshletPipelineHandle> m_meshletPipelines;
		std::map<std::vector<nvrhi::ITexture*>, nvrhi::BindingSetHandle> m_bindingSets;

		nvrhi::RenderState CreateRenderState(const nvrhi::FramebufferInfo& framebufferInfo, bool depthTest, bool depthWrite,
			nvrhi::ComparisonFunc depthFunc, NvrhiStencilMode stencilMode) const;
		nvrhi::BindingLayoutVector GetBindingLayouts(nvrhi::IBindingLayout* rendererLayout) const;

	public:
		bool Create(const Material* material, Buffer::Layout vertexBufferLayout);
		void Delete();

		nvrhi::IGraphicsPipeline* GetPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
			nvrhi::PrimitiveType primitiveType = nvrhi::PrimitiveType::TriangleList, bool depthTest = true, bool depthWrite = true,
			nvrhi::ComparisonFunc depthFunc = nvrhi::ComparisonFunc::Less, NvrhiStencilMode stencilMode = NvrhiStencilMode::None);
		/* For materials using a mesh shader */
		nvrhi::IMeshletPipeline* GetMeshletPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
			NvrhiStencilMode stencilMode = NvrhiStencilMode::None);
		void SetUniform(const std::string& name, const float* values, uint32_t valueCount = 1);
		void SetUniform(const std::string& name, const int32_t* values, uint32_t valueCount = 1);
		/* Uploads the uniform block and appends the material descriptor sets */
		void Bind(nvrhi::BindingSetVector& bindings, const NvrhiMaterialResources& resources, const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr);
		void UpdateBufferData(uint32_t bufferIndex, uint32_t location = ~0, uint32_t size = ~0);
		/* Cached binding sets keep their textures alive, called when renderer textures are replaced */
		void ClearBindingSets();
	};
}
