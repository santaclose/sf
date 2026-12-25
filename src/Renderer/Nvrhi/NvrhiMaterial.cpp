#include "NvrhiMaterial.h"

#include <algorithm>
#include <iostream>
#include <cassert>

#include <Bitmap.h>
#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiTexture.h>

/* Every draw writes a new version of the uniform block, this bounds draws per material per frame */
#define UNIFORM_BUFFER_MAX_VERSIONS 16384
/* Every LOD group's impostors with the same material share it, so it's as many as the draws in a frame, see SHARED_BUFFER_MAX_VERSIONS */
#define IMPOSTOR_UNIFORM_BUFFER_MAX_VERSIONS 65536

namespace sf
{
	namespace
	{
		nvrhi::Format GetVertexFormat(DataType dataType)
		{
			switch (dataType)
			{
			case DataType::f32: return nvrhi::Format::R32_FLOAT;
			case DataType::vec2f32: return nvrhi::Format::RG32_FLOAT;
			case DataType::vec3f32: return nvrhi::Format::RGB32_FLOAT;
			case DataType::vec4f32: return nvrhi::Format::RGBA32_FLOAT;
			case DataType::vec4u8: return nvrhi::Format::RGBA8_UINT;
			case DataType::vec4u16: return nvrhi::Format::RGBA16_UINT;
			default:
				assert(!"Vertex attribute data type not handled");
				return nvrhi::Format::UNKNOWN;
			}
		}

		nvrhi::TextureDimension GetNvrhiDimension(Renderer::Nvrhi::TextureDimension dimension)
		{
			switch (dimension)
			{
			case Renderer::Nvrhi::TextureDimension::Texture2D: return nvrhi::TextureDimension::Texture2D;
			case Renderer::Nvrhi::TextureDimension::Texture3D: return nvrhi::TextureDimension::Texture3D;
			case Renderer::Nvrhi::TextureDimension::TextureCube: return nvrhi::TextureDimension::TextureCube;
			case Renderer::Nvrhi::TextureDimension::Texture2DArray: return nvrhi::TextureDimension::Texture2DArray;
			}
			return nvrhi::TextureDimension::Unknown;
		}
	}
}

bool sf::NvrhiMaterial::Create(const Material* material, const ShaderVariant& variant)
{
	this->material = material;
	assert(material != nullptr);
	this->variant = variant;
	nvrhi::IDevice* device = Renderer::Nvrhi::GetDevice();
	usesParticleBuffer = variant.particleBufferLayout.GetBitmask() != 0u;
	if (!Renderer::Nvrhi::CreateProgram(*material, variant, program))
		return false;

	std::vector<nvrhi::VertexAttributeDesc> attributes;
	const Buffer::LayoutInfo& layout = variant.vertexBufferLayout.GetInfo();
	for (const std::pair<const Buffer::Component, Buffer::ComponentInfo>& componentPair : layout.components)
	{
		const Buffer::ComponentInfo& componentInfo = componentPair.second;
		attributes.push_back(nvrhi::VertexAttributeDesc()
			.setName("VA" + std::to_string(attributes.size()))
			.setFormat(GetVertexFormat(componentInfo.dataType))
			.setOffset(componentInfo.byteOffset)
			.setElementStride(layout.GetSize())
			.setBufferIndex(0));
	}
	if (program.vertex)
		inputLayout = device->createInputLayout(attributes.data(), (uint32_t) attributes.size(), program.vertex);

	/* The uniform block is always bound so the descriptor set is never empty */
	uint32_t uniformBufferSize = glm::max(16u, (program.uniformBlockSize + 15u) & ~15u);
	uniformData = program.uniformDefaults;
	uniformData.resize(uniformBufferSize, 0);
	uniformBuffer = device->createBuffer(nvrhi::BufferDesc()
		.setByteSize(uniformBufferSize)
		.setIsConstantBuffer(true)
		.setIsVolatile(true)
		.setMaxVersions(variant.part == Renderer::ShaderPart::Impostor ? IMPOSTOR_UNIFORM_BUFFER_MAX_VERSIONS : UNIFORM_BUFFER_MAX_VERSIONS)
		.setDebugName("Material uniforms"));

	nvrhi::BindingLayoutDesc materialLayoutDesc;
	materialLayoutDesc.setVisibility(nvrhi::ShaderType::All)
		.setRegisterSpaceAndDescriptorSet(Renderer::Nvrhi::MaterialDescriptorSet)
		.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
		.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
	for (const Renderer::Nvrhi::ShaderTexture& texture : program.textures)
	{
		materialLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(texture.textureBinding));
		materialLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(texture.samplerBinding));
	}
	materialLayout = device->createBindingLayout(materialLayoutDesc);

	if (material->buffers.size() > 0 || usesParticleBuffer)
	{
		nvrhi::BindingLayoutDesc bufferLayoutDesc;
		bufferLayoutDesc.setVisibility(nvrhi::ShaderType::All)
			.setRegisterSpaceAndDescriptorSet(Renderer::Nvrhi::MaterialBufferDescriptorSet)
			.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0));
		nvrhi::BindingSetDesc bufferSetDesc;
		for (uint32_t i = 0; i < material->buffers.size(); i++)
		{
			const MaterialBuffer& materialBuffer = material->buffers[i];
			/* Buffers without data are not bound in OpenGL, Vulkan needs something there */
			uint32_t byteSize = materialBuffer.pointer == nullptr ? 16u : glm::max(4u, materialBuffer.size);
			buffers.push_back(device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(byteSize)
				.setStructStride(4)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName(materialBuffer.name)));
			if (materialBuffer.pointer != nullptr)
				Renderer::Nvrhi::GetCommandList()->writeBuffer(buffers.back(), materialBuffer.pointer, materialBuffer.size);
			bufferLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(i));
			bufferSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(i, buffers.back()));
		}
		if (usesParticleBuffer)
			bufferLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV((uint32_t) material->buffers.size()));
		bufferLayout = device->createBindingLayout(bufferLayoutDesc);
		if (!usesParticleBuffer)
			bufferBindingSet = device->createBindingSet(bufferSetDesc, bufferLayout);
	}
	return true;
}

void sf::NvrhiMaterial::Delete()
{
	pipelines.clear();
	meshletPipelines.clear();
	bindingSets.clear();
	bufferBindingSet = nullptr;
	particleBufferBindingSets.clear();
	buffers.clear();
	textures.clear();
	lastBoundTextures.clear();
	uniformBuffer = nullptr;
	materialLayout = nullptr;
	bufferLayout = nullptr;
	inputLayout = nullptr;
	program = Renderer::Nvrhi::ShaderProgram();
}

nvrhi::RenderState sf::NvrhiMaterial::CreateRenderState(const nvrhi::FramebufferInfo& framebufferInfo, bool depthTest, bool depthWrite,
	nvrhi::ComparisonFunc depthFunc, NvrhiStencilMode stencilMode) const
{
	const Material& pipelineMaterial = GetPipelineMaterial(*material, variant.part);
	nvrhi::RenderState renderState;
	nvrhi::RasterState& raster = renderState.rasterState;
	raster.cullMode = pipelineMaterial.isDoubleSided ? nvrhi::RasterCullMode::None : nvrhi::RasterCullMode::Back;
	raster.frontCounterClockwise = true; // OpenGL default winding
	switch (pipelineMaterial.drawMode)
	{
	case MaterialDrawMode::Fill:
		raster.fillMode = nvrhi::RasterFillMode::Solid;
		break;
	case MaterialDrawMode::Lines:
		raster.fillMode = nvrhi::RasterFillMode::Wireframe;
		break;
	}

	nvrhi::DepthStencilState& depthStencil = renderState.depthStencilState;
	bool hasDepth = framebufferInfo.depthFormat != nvrhi::Format::UNKNOWN;
	depthStencil.depthTestEnable = hasDepth && depthTest;
	depthStencil.depthWriteEnable = hasDepth && depthTest && depthWrite;
	depthStencil.depthFunc = depthFunc;
	depthStencil.stencilEnable = hasDepth && stencilMode != NvrhiStencilMode::None;
	if (stencilMode == NvrhiStencilMode::SkipMasked)
	{
		depthStencil.setStencilRefValue(0).setStencilWriteMask(0)
			.setFrontFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal))
			.setBackFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal));
	}
	else if (stencilMode == NvrhiStencilMode::WriteMask)
	{
		depthStencil.depthTestEnable = false;
		depthStencil.depthWriteEnable = false;
		nvrhi::DepthStencilState::StencilOpDesc replace = nvrhi::DepthStencilState::StencilOpDesc()
			.setPassOp(nvrhi::StencilOp::Replace).setStencilFunc(nvrhi::ComparisonFunc::Always);
		depthStencil.setStencilRefValue(1).setFrontFaceStencil(replace).setBackFaceStencil(replace);
	}

	nvrhi::BlendState& blend = renderState.blendState;
	blend.alphaToCoverageEnable = pipelineMaterial.usesAlphaToCoverage;
	nvrhi::BlendState::RenderTarget& target = blend.targets[0];
	switch (pipelineMaterial.blendMode)
	{
	case MaterialBlendMode::None:
		target.blendEnable = false;
		break;
	case MaterialBlendMode::Alpha:
		target.setBlendEnable(true)
			.setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
			.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One);
		break;
	case MaterialBlendMode::Multiply:
		target.setBlendEnable(true)
			.setSrcBlend(nvrhi::BlendFactor::DstColor).setDestBlend(nvrhi::BlendFactor::Zero)
			.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One);
		break;
	case MaterialBlendMode::Add:
		target.setBlendEnable(true)
			.setSrcBlend(nvrhi::BlendFactor::One).setDestBlend(nvrhi::BlendFactor::One)
			.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One);
		break;
	}
	if (stencilMode == NvrhiStencilMode::WriteMask)
	{
		blend.alphaToCoverageEnable = false;
		target.setColorWriteMask(nvrhi::ColorMask(0));
	}
	return renderState;
}

nvrhi::BindingLayoutVector sf::NvrhiMaterial::GetBindingLayouts(nvrhi::IBindingLayout* rendererLayout) const
{
	nvrhi::BindingLayoutVector layouts = { rendererLayout, materialLayout };
	if (bufferLayout)
		layouts.push_back(bufferLayout);
	return layouts;
}

nvrhi::IGraphicsPipeline* sf::NvrhiMaterial::GetPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
	nvrhi::PrimitiveType primitiveType, bool depthTest, bool depthWrite, nvrhi::ComparisonFunc depthFunc, NvrhiStencilMode stencilMode)
{
	assert(program.vertex);
	uint64_t key = ((uint64_t) framebufferInfo.colorFormats[0] << 40) | ((uint64_t) framebufferInfo.depthFormat << 24) |
		((uint64_t) primitiveType << 16) | ((uint64_t) stencilMode << 14) | ((uint64_t) depthFunc << 10) | ((uint64_t) depthWrite << 9) | ((uint64_t) depthTest << 8) | framebufferInfo.sampleCount;
	std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle>::iterator it = pipelines.find(key);
	if (it != pipelines.end())
		return it->second;

	nvrhi::GraphicsPipelineDesc desc;
	desc.VS = program.vertex;
	desc.HS = program.tessControl;
	desc.DS = program.tessEvaluation;
	desc.PS = program.fragment;
	desc.inputLayout = inputLayout;
	if (GetPipelineMaterial(*material, variant.part).UsesTessellation())
	{
		desc.primType = nvrhi::PrimitiveType::PatchList;
		desc.patchControlPoints = material->tessPatchVertexCount;
	}
	else
		desc.primType = primitiveType;
	desc.bindingLayouts = GetBindingLayouts(rendererLayout);
	desc.renderState = CreateRenderState(framebufferInfo, depthTest, depthWrite, depthFunc, stencilMode);

	nvrhi::GraphicsPipelineHandle pipeline = Renderer::Nvrhi::GetDevice()->createGraphicsPipeline(desc, framebufferInfo);
	pipelines[key] = pipeline;
	return pipeline;
}

nvrhi::IMeshletPipeline* sf::NvrhiMaterial::GetMeshletPipeline(const nvrhi::FramebufferInfo& framebufferInfo, nvrhi::IBindingLayout* rendererLayout,
	NvrhiStencilMode stencilMode)
{
	assert(program.mesh);
	uint64_t key = ((uint64_t) framebufferInfo.colorFormats[0] << 40) | ((uint64_t) framebufferInfo.depthFormat << 24) |
		((uint64_t) stencilMode << 14) | framebufferInfo.sampleCount;
	std::unordered_map<uint64_t, nvrhi::MeshletPipelineHandle>::iterator it = meshletPipelines.find(key);
	if (it != meshletPipelines.end())
		return it->second;

	nvrhi::MeshletPipelineDesc desc;
	desc.MS = program.mesh;
	desc.PS = program.fragment;
	desc.primType = nvrhi::PrimitiveType::TriangleList;
	desc.bindingLayouts = GetBindingLayouts(rendererLayout);
	desc.renderState = CreateRenderState(framebufferInfo, true, true, nvrhi::ComparisonFunc::Less, stencilMode);

	nvrhi::MeshletPipelineHandle pipeline = Renderer::Nvrhi::GetDevice()->createMeshletPipeline(desc, framebufferInfo);
	meshletPipelines[key] = pipeline;
	return pipeline;
}

void sf::NvrhiMaterial::SetUniform(const std::string& name, const float* values, uint32_t valueCount)
{
	std::unordered_map<std::string, Renderer::Nvrhi::ShaderUniform>::iterator uniform = program.uniforms.find(name);
	if (uniform != program.uniforms.end())
		Renderer::Nvrhi::WriteUniform(uniformData.data(), uniform->second, values, valueCount);
}

void sf::NvrhiMaterial::SetUniform(const std::string& name, const int32_t* values, uint32_t valueCount)
{
	std::unordered_map<std::string, Renderer::Nvrhi::ShaderUniform>::iterator uniform = program.uniforms.find(name);
	if (uniform != program.uniforms.end())
		Renderer::Nvrhi::WriteUniform(uniformData.data(), uniform->second, values, valueCount);
}

void sf::NvrhiMaterial::BindUniform(const std::string& name, const Uniform& unif, std::unordered_map<std::string, nvrhi::ITexture*>& boundTextures)
{
	switch (unif.dataType)
	{
	case DataType::bitmap:
		/* Programs with only one of the fragment shader's parts don't have the other's textures */
		if (variant.part != Renderer::ShaderPart::Full && std::none_of(program.textures.begin(), program.textures.end(),
			[&](const Renderer::Nvrhi::ShaderTexture& shaderTexture) { return shaderTexture.name == name; }))
			break;
		if (unif.data.p != nullptr)
		{
			nvrhi::TextureHandle& texture = textures[unif.data.p];
			if (!texture)
				texture = Renderer::Nvrhi::CreateTextureFromBitmap(*((const Bitmap*) unif.data.p));
			boundTextures[name] = texture;
			lastBoundTextures[name] = texture;
		}
		else if (lastBoundTextures.find(name) != lastBoundTextures.end())
		{
			/* GlMaterial leaves the previous texture bound when none is provided and games rely on it,
			   e.g. only the first piece of a mesh overriding a sampler */
			boundTextures[name] = lastBoundTextures[name];
		}
		break;
	case DataType::cubemap:
		break; // cubemaps from the OpenGL backend are not available here, they sample black
	case DataType::f32:
		SetUniform(name, &unif.data.f32);
		break;
	case DataType::i32:
		SetUniform(name, &unif.data.i32);
		break;
	case DataType::b:
	case DataType::u32:
		SetUniform(name, (const int32_t*) &unif.data.u32);
		break;
	case DataType::vec2f32:
	case DataType::vec3f32:
	case DataType::vec4f32:
		if (unif.data.p != nullptr)
			SetUniform(name, (const float*) unif.data.p, GetDataTypeSize(unif.dataType) / 4);
		break;
	case DataType::vec2i32:
	case DataType::vec3i32:
	case DataType::vec4i32:
	case DataType::vec2u32:
	case DataType::vec3u32:
	case DataType::vec4u32:
		if (unif.data.p != nullptr)
			SetUniform(name, (const int32_t*) unif.data.p, GetDataTypeSize(unif.dataType) / 4);
		break;
	default:
		assert(!"Data type not handled");
		break;
	}
}

void sf::NvrhiMaterial::Bind(nvrhi::BindingSetVector& bindings, const NvrhiMaterialResources& resources, const std::unordered_map<std::string, UniformData>* uniformOverrides,
	nvrhi::IBuffer* particleBuffer, const std::unordered_map<std::string, Uniform>* impostorUniforms)
{
	std::unordered_map<std::string, nvrhi::ITexture*> boundTextures;
	for (const std::pair<const std::string, Uniform>& uniformPair : material->uniforms)
	{
		const std::string& name = uniformPair.first;
		Uniform unif = uniformPair.second;
		if (impostorUniforms != nullptr && impostorUniforms->find(name) != impostorUniforms->end())
			continue;
		if (uniformOverrides != nullptr && uniformOverrides->find(name) != uniformOverrides->end())
			unif.data = uniformOverrides->at(name);
		BindUniform(name, unif, boundTextures);
	}
	if (impostorUniforms != nullptr)
		for (const std::pair<const std::string, Uniform>& uniformPair : *impostorUniforms)
			BindUniform(uniformPair.first, uniformPair.second, boundTextures);
	for (const std::pair<const std::string, RendererUniform>& uniformPair : material->rendererUniforms)
	{
		uint32_t index = (uint32_t) uniformPair.second.data;
		if (resources.rendererTextures != nullptr && index < resources.rendererTextures->size() && (*resources.rendererTextures)[index] != nullptr)
			boundTextures[uniformPair.first] = (*resources.rendererTextures)[index];
	}

	std::vector<nvrhi::ITexture*> textures;
	textures.reserve(program.textures.size());
	for (const Renderer::Nvrhi::ShaderTexture& shaderTexture : program.textures)
	{
		nvrhi::ITexture* texture = resources.blackTextures[(uint32_t) shaderTexture.dimension];
		std::unordered_map<std::string, nvrhi::ITexture*>::iterator bound = boundTextures.find(shaderTexture.name);
		if (bound != boundTextures.end() && bound->second->getDesc().dimension == GetNvrhiDimension(shaderTexture.dimension))
			texture = bound->second;
		textures.push_back(texture);
	}

	nvrhi::BindingSetHandle& bindingSet = bindingSets[textures];
	if (!bindingSet)
	{
		nvrhi::BindingSetDesc desc;
		desc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, uniformBuffer));
		for (uint32_t i = 0; i < program.textures.size(); i++)
		{
			bool isRendererTexture = material->rendererUniforms.find(program.textures[i].name) != material->rendererUniforms.end();
			desc.addItem(nvrhi::BindingSetItem::Texture_SRV(program.textures[i].textureBinding, textures[i]));
			desc.addItem(nvrhi::BindingSetItem::Sampler(program.textures[i].samplerBinding, isRendererTexture ? resources.rendererSampler : resources.sampler));
		}
		bindingSet = Renderer::Nvrhi::GetDevice()->createBindingSet(desc, materialLayout);
	}

	/* Pieces of a mesh usually share their uniforms, every write uses up a version of the volatile buffer */
	if (uploadFrameIndex != Renderer::Nvrhi::GetFrameIndex() || uploadedUniformData != uniformData)
	{
		Renderer::Nvrhi::GetCommandList()->writeBuffer(uniformBuffer, uniformData.data(), uniformData.size());
		uploadedUniformData = uniformData;
		uploadFrameIndex = Renderer::Nvrhi::GetFrameIndex();
	}
	bindings.push_back(bindingSet);
	if (usesParticleBuffer)
	{
		assert(particleBuffer != nullptr);
		nvrhi::BindingSetHandle& particleBindingSet = particleBufferBindingSets[particleBuffer];
		if (!particleBindingSet)
		{
			nvrhi::BindingSetDesc desc;
			for (uint32_t i = 0; i < buffers.size(); i++)
				desc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(i, buffers[i]));
			desc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV((uint32_t) buffers.size(), particleBuffer));
			particleBindingSet = Renderer::Nvrhi::GetDevice()->createBindingSet(desc, bufferLayout);
		}
		bindings.push_back(particleBindingSet);
	}
	else if (bufferBindingSet)
		bindings.push_back(bufferBindingSet);
}

void sf::NvrhiMaterial::ReleaseParticleBuffer(nvrhi::IBuffer* particleBuffer)
{
	particleBufferBindingSets.erase(particleBuffer);
}

void sf::NvrhiMaterial::ClearBindingSets()
{
	bindingSets.clear();
}

void sf::NvrhiMaterial::InvalidateBitmap(const Bitmap& bitmap)
{
	std::unordered_map<const void*, nvrhi::TextureHandle>::iterator it = textures.find(&bitmap);
	if (it == textures.end())
		return;
	nvrhi::ITexture* texture = it->second;
	std::erase_if(lastBoundTextures, [&](const auto& pair) { return pair.second == texture; });
	std::erase_if(bindingSets, [&](const auto& pair) { return std::find(pair.first.begin(), pair.first.end(), texture) != pair.first.end(); });
	textures.erase(it);
}

void sf::NvrhiMaterial::UpdateBufferData(uint32_t bufferIndex, uint32_t location, uint32_t size)
{
	assert(bufferIndex < material->buffers.size());
	const MaterialBuffer& materialBuffer = material->buffers[bufferIndex];
	if (materialBuffer.pointer == nullptr)
		return;
	if (location != ~0u)
		Renderer::Nvrhi::GetCommandList()->writeBuffer(buffers[bufferIndex], materialBuffer.pointer + location, size, location);
	else
		Renderer::Nvrhi::GetCommandList()->writeBuffer(buffers[bufferIndex], materialBuffer.pointer, materialBuffer.size);
}
