#include "NvrhiVector.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include <Renderer/VectorShapes.h>
#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiShader.h>

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		using VectorShapes::Vertex;
		using VectorShapes::AtlasTextureWidth;

		struct PushConstants
		{
			glm::mat4 positionToClip;
			float gradientCount;
			float padding[3];
		};

		/* GPU copy of a built slughorn::Atlas */
		struct GpuAtlas
		{
			nvrhi::TextureHandle curveTexture;
			nvrhi::TextureHandle bandTexture;
			nvrhi::TextureHandle gradientTexture;
			nvrhi::BindingSetHandle bindingSet;
			uint32_t gradientCount = 0;
		};

		struct Font
		{
			bool valid = false;
			bool hasOutlines = false;
			VectorShapes::Font shapes;
			GpuAtlas atlas;
		};

		struct VectorGraphicData
		{
			bool valid = false;
			VectorShapes::Graphic graphic;
			GpuAtlas atlas;
		};

		struct VectorState
		{
			bool failed = false;
			nvrhi::BindingLayoutHandle bindingLayout;
			nvrhi::ShaderHandle vertexShader;
			nvrhi::ShaderHandle fragmentShader;
			nvrhi::InputLayoutHandle inputLayout;
			nvrhi::SamplerHandle gradientSampler;
			nvrhi::TextureHandle emptyGradientTexture;
			std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> pipelines;
			nvrhi::BufferHandle vertexBuffer;
			std::unordered_map<std::string, Font> fonts;
			std::unordered_map<const VectorGraphic*, VectorGraphicData> vectorGraphics;
		};
		VectorState* state = nullptr;

		bool Initialize()
		{
			if (state != nullptr)
				return !state->failed;
			state = new VectorState();
			nvrhi::IDevice* device = GetDevice();

			std::string vertexSource, fragmentSource;
			if (VectorShapes::ReadFile("assets/shaders/slug.vert.glsl", vertexSource) && VectorShapes::ReadFile("assets/shaders/slug.frag.glsl", fragmentSource))
			{
				state->vertexShader = CreateShader(nvrhi::ShaderType::Vertex, vertexSource, "assets/shaders/slug.vert.glsl");
				state->fragmentShader = CreateShader(nvrhi::ShaderType::Pixel, fragmentSource, "assets/shaders/slug.frag.glsl");
			}
			if (!state->vertexShader || !state->fragmentShader)
			{
				std::cout << "[NvrhiVector] Could not create the slug shaders, text and VectorImages will not be drawn" << std::endl;
				state->failed = true;
				return false;
			}

			/* Locations follow the attribute order */
			const nvrhi::VertexAttributeDesc attributes[] = {
				nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(offsetof(Vertex, position)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("EMCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(Vertex, emCoord)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("COLOR").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, color)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("BANDTRANSFORM").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, bandTransform)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("SHAPEDATA").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, shapeData)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("GRADIENTX").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, gradientX)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("GRADIENTY").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, gradientY)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("STROKERADIUS").setFormat(nvrhi::Format::R32_FLOAT).setOffset(offsetof(Vertex, strokeRadius)).setElementStride(sizeof(Vertex))
			};
			state->inputLayout = device->createInputLayout(attributes, (uint32_t) std::size(attributes), state->vertexShader);

			state->bindingLayout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
				.setVisibility(nvrhi::ShaderType::All)
				.setRegisterSpaceAndDescriptorSet(0)
				.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
				.addItem(nvrhi::BindingLayoutItem::Sampler(3))
				.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PushConstants))));

			state->gradientSampler = device->createSampler(nvrhi::SamplerDesc()
				.setAllFilters(true)
				.setAllAddressModes(nvrhi::SamplerAddressMode::ClampToEdge));

			/* Bound when an atlas has no gradients */
			const uint32_t white = 0xFFFFFFFF;
			state->emptyGradientTexture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(1).setHeight(1)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName("Empty gradient strip"));
			GetCommandList()->writeTexture(state->emptyGradientTexture, 0, 0, &white, sizeof(white));
			return true;
		}

		nvrhi::TextureHandle UploadAtlasTexture(const slughorn::Atlas::TextureData& data, const char* debugName)
		{
			nvrhi::Format format;
			uint32_t texelSize;
			switch (data.format)
			{
			case slughorn::Atlas::TextureData::Format::RGBA32F: format = nvrhi::Format::RGBA32_FLOAT; texelSize = 16; break;
			case slughorn::Atlas::TextureData::Format::RGBA16F: format = nvrhi::Format::RGBA16_FLOAT; texelSize = 8; break;
			case slughorn::Atlas::TextureData::Format::RG16UI: format = nvrhi::Format::RG16_UINT; texelSize = 4; break;
			case slughorn::Atlas::TextureData::Format::RGBA16UI: format = nvrhi::Format::RGBA16_UINT; texelSize = 8; break;
			case slughorn::Atlas::TextureData::Format::RGBA8: format = nvrhi::Format::RGBA8_UNORM; texelSize = 4; break;
			default:
				std::cout << "[NvrhiVector] Unsupported atlas texture format for " << debugName << std::endl;
				return nullptr;
			}
			if (data.empty() || data.width == 0 || data.height == 0)
				return nullptr;
			nvrhi::TextureHandle texture = GetDevice()->createTexture(nvrhi::TextureDesc()
				.setWidth(data.width).setHeight(data.height)
				.setFormat(format)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName(debugName));
			GetCommandList()->writeTexture(texture, 0, 0, data.bytes.data(), data.width * texelSize);
			return texture;
		}

		bool CreateGpuAtlas(const slughorn::Atlas& atlas, GpuAtlas& gpuAtlas)
		{
			if (atlas.getTextureWidth() != AtlasTextureWidth)
			{
				std::cout << "[NvrhiVector] Atlas texture width must be " << AtlasTextureWidth << std::endl;
				return false;
			}
			gpuAtlas.curveTexture = UploadAtlasTexture(atlas.getCurveTextureData(), "Slug curves");
			gpuAtlas.bandTexture = UploadAtlasTexture(atlas.getBandTextureData(), "Slug bands");
			if (!gpuAtlas.curveTexture || !gpuAtlas.bandTexture)
				return false;
			gpuAtlas.gradientTexture = UploadAtlasTexture(atlas.getGradientTextureData(), "Slug gradients");
			gpuAtlas.gradientCount = gpuAtlas.gradientTexture ? atlas.getGradientTextureData().height : 1;
			if (!gpuAtlas.gradientTexture)
				gpuAtlas.gradientTexture = state->emptyGradientTexture;
			gpuAtlas.bindingSet = GetDevice()->createBindingSet(nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, gpuAtlas.curveTexture))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(1, gpuAtlas.bandTexture))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(2, gpuAtlas.gradientTexture))
				.addItem(nvrhi::BindingSetItem::Sampler(3, state->gradientSampler))
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(PushConstants))), state->bindingLayout);
			return true;
		}

		/* The first outlined text using a font rebuilds its atlas with the outline shapes */
		Font* GetFont(const char* fontPath, bool withOutlines)
		{
			std::unordered_map<std::string, Font>::iterator it = state->fonts.find(fontPath);
			if (it != state->fonts.end() && (!it->second.valid || !withOutlines || it->second.hasOutlines))
				return it->second.valid ? &it->second : nullptr;
			Font& font = state->fonts[fontPath];
			font = Font();
			slughorn::Atlas atlas(AtlasTextureWidth);
			if (!VectorShapes::BuildFont(fontPath, withOutlines, atlas, font.shapes) || !CreateGpuAtlas(atlas, font.atlas))
				return nullptr;
			font.valid = true;
			font.hasOutlines = withOutlines;
			return &font;
		}

		VectorGraphicData* GetVectorGraphicData(const VectorGraphic& vectorGraphic)
		{
			std::unordered_map<const VectorGraphic*, VectorGraphicData>::iterator it = state->vectorGraphics.find(&vectorGraphic);
			if (it != state->vectorGraphics.end())
				return it->second.valid ? &it->second : nullptr;
			VectorGraphicData& data = state->vectorGraphics[&vectorGraphic];
			slughorn::Atlas atlas(AtlasTextureWidth);
			VectorShapes::BuildGraphic(vectorGraphic, atlas, data.graphic);
			if (!CreateGpuAtlas(atlas, data.atlas))
				return nullptr;
			data.valid = true;
			return &data;
		}

		/* depthTest hides the shapes behind closer geometry without writing depth, like the other transparent draws */
		nvrhi::IGraphicsPipeline* GetPipeline(nvrhi::IFramebuffer* framebuffer, bool depthTest, NvrhiStencilMode stencilMode)
		{
			const nvrhi::FramebufferInfoEx& framebufferInfo = framebuffer->getFramebufferInfo();
			bool hasDepth = framebufferInfo.depthFormat != nvrhi::Format::UNKNOWN;
			depthTest = depthTest && hasDepth;
			bool skipMasked = hasDepth && stencilMode == NvrhiStencilMode::SkipMasked;
			uint64_t key = ((uint64_t) framebufferInfo.colorFormats[0] << 40) | ((uint64_t) framebufferInfo.depthFormat << 24) |
				((uint64_t) skipMasked << 17) | ((uint64_t) depthTest << 16) | framebufferInfo.sampleCount;
			nvrhi::GraphicsPipelineHandle& pipeline = state->pipelines[key];
			if (pipeline)
				return pipeline;

			nvrhi::RenderState renderState;
			renderState.rasterState.setCullNone();
			renderState.depthStencilState.setDepthTestEnable(depthTest).setDepthWriteEnable(false)
				.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual).setStencilEnable(skipMasked);
			/* Same stencil test as NvrhiMaterial, only draws where the render targets inside this one are not */
			if (skipMasked)
				renderState.depthStencilState.setStencilRefValue(0).setStencilWriteMask(0)
					.setFrontFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal))
					.setBackFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal));
			/* Same blending as the OpenGL text and sprites */
			renderState.blendState.targets[0].setBlendEnable(true)
				.setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One);
			pipeline = GetDevice()->createGraphicsPipeline(nvrhi::GraphicsPipelineDesc()
				.setVertexShader(state->vertexShader)
				.setPixelShader(state->fragmentShader)
				.setInputLayout(state->inputLayout)
				.setPrimType(nvrhi::PrimitiveType::TriangleList)
				.setRenderState(renderState)
				.addBindingLayout(state->bindingLayout), framebufferInfo);
			return pipeline;
		}

		void Draw(const GpuAtlas& atlas, const std::vector<Vertex>& vertices, const VectorTarget& target, const glm::mat4& positionToClip,
			bool depthTest = false, NvrhiStencilMode stencilMode = NvrhiStencilMode::None)
		{
			if (vertices.empty())
				return;
			nvrhi::IGraphicsPipeline* pipeline = GetPipeline(target.framebuffer, depthTest, stencilMode);
			if (pipeline == nullptr)
				return;
			nvrhi::ICommandList* commandList = GetCommandList();
			size_t byteSize = vertices.size() * sizeof(Vertex);
			if (!state->vertexBuffer || state->vertexBuffer->getDesc().byteSize < byteSize)
			{
				size_t capacity = 64 * sizeof(Vertex);
				while (capacity < byteSize)
					capacity *= 2;
				state->vertexBuffer = GetDevice()->createBuffer(nvrhi::BufferDesc()
					.setByteSize(capacity)
					.setIsVertexBuffer(true)
					.setInitialState(nvrhi::ResourceStates::VertexBuffer)
					.setKeepInitialState(true)
					.setDebugName("Slug vertices"));
			}
			commandList->writeBuffer(state->vertexBuffer, vertices.data(), byteSize);

			nvrhi::GraphicsState graphicsState;
			graphicsState.pipeline = pipeline;
			graphicsState.framebuffer = target.framebuffer;
			graphicsState.viewport.addViewportAndScissorRect(target.viewport);
			graphicsState.bindings = { atlas.bindingSet };
			graphicsState.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(state->vertexBuffer).setSlot(0).setOffset(0) };
			commandList->setGraphicsState(graphicsState);
			PushConstants pushConstants = { positionToClip, (float) atlas.gradientCount, { 0.0f, 0.0f, 0.0f } };
			commandList->setPushConstants(&pushConstants, sizeof(pushConstants));
			commandList->draw(nvrhi::DrawArguments().setVertexCount((uint32_t) vertices.size()));
		}
	}
}

void sf::Renderer::Nvrhi::DrawVectorText(const Text& text, const glm::vec2& anchor, const VectorTarget& target)
{
	if (text.fontPath == nullptr || text.string == nullptr || !Initialize())
		return;
	Font* font = GetFont(text.fontPath, text.outlineWidth > 0.0f);
	if (font == nullptr)
		return;
	std::vector<Vertex> vertices;
	VectorShapes::AppendText(text, font->shapes, anchor, vertices);
	Draw(font->atlas, vertices, target, VectorShapes::PixelsToClip(target.size));
}

void sf::Renderer::Nvrhi::DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const VectorTarget& target)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	VectorShapes::AppendGraphic(data->graphic, topLeft, scale, vertices);
	Draw(data->atlas, vertices, target, VectorShapes::PixelsToClip(target.size));
}

void sf::Renderer::Nvrhi::DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
	float pixelsPerUnit, const glm::mat4& worldToClip, NvrhiStencilMode stencilMode, const VectorTarget& target)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	VectorShapes::AppendGraphicInWorld(data->graphic, topLeft, right, down, pixelsPerUnit, vertices);
	Draw(data->atlas, vertices, target, worldToClip, true, stencilMode);
}

void sf::Renderer::Nvrhi::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	if (state != nullptr)
		state->vectorGraphics.erase(&vectorGraphic);
}

void sf::Renderer::Nvrhi::TerminateVector()
{
	delete state;
	state = nullptr;
}