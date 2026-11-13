#include "NvrhiImGui.h"

#include <vector>
#include <unordered_map>
#include <cassert>

#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiShader.h>

namespace sf::Renderer::Nvrhi::ImGuiRenderer
{
	namespace
	{
		const char* vertexShaderSource = R"(#version 460
layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;
layout(push_constant) uniform PushConstants { vec2 scale; vec2 translate; } pc;
layout(location = 0) out vec2 fUV;
layout(location = 1) out vec4 fColor;
void main()
{
	fUV = inUV;
	fColor = inColor;
	gl_Position = vec4(inPosition * pc.scale + pc.translate, 0.0, 1.0);
}
)";
		const char* fragmentShaderSource = R"(#version 460
layout(set = 0, binding = 0) uniform texture2D tex;
layout(set = 0, binding = 1) uniform sampler texSampler;
layout(location = 0) in vec2 fUV;
layout(location = 1) in vec4 fColor;
layout(location = 0) out vec4 outColor;
void main()
{
	outColor = fColor * texture(sampler2D(tex, texSampler), fUV);
}
)";

		struct PushConstants
		{
			float scale[2];
			float translate[2];
		};

		struct State
		{
			nvrhi::ShaderHandle vertexShader;
			nvrhi::ShaderHandle fragmentShader;
			nvrhi::InputLayoutHandle inputLayout;
			nvrhi::BindingLayoutHandle bindingLayout;
			nvrhi::SamplerHandle sampler;
			std::unordered_map<nvrhi::Format, nvrhi::GraphicsPipelineHandle> pipelines;
			nvrhi::BufferHandle vertexBuffer;
			nvrhi::BufferHandle indexBuffer;
			std::vector<ImDrawVert> vertices;
			std::vector<ImDrawIdx> indices;
			std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> bindingSets;
		};
		State* state = nullptr;

		void UploadTexturePixels(ImTextureData* texture, nvrhi::ITexture* target)
		{
			Nvrhi::GetCommandList()->writeTexture(target, 0, 0, texture->GetPixels(), texture->GetPitch());
		}

		void UpdateTexture(ImTextureData* texture)
		{
			if (texture->Status == ImTextureStatus_WantCreate)
			{
				assert(texture->Format == ImTextureFormat_RGBA32);
				nvrhi::TextureHandle* handle = new nvrhi::TextureHandle(Nvrhi::GetDevice()->createTexture(nvrhi::TextureDesc()
					.setWidth(texture->Width)
					.setHeight(texture->Height)
					.setFormat(nvrhi::Format::RGBA8_UNORM)
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("ImGui texture")));
				UploadTexturePixels(texture, *handle);
				texture->BackendUserData = handle;
				texture->SetTexID(GetTextureId(*handle));
				texture->SetStatus(ImTextureStatus_OK);
			}
			else if (texture->Status == ImTextureStatus_WantUpdates)
			{
				/* writeTexture uploads whole subresources, so the update rectangles are ignored */
				nvrhi::TextureHandle* handle = (nvrhi::TextureHandle*) texture->BackendUserData;
				UploadTexturePixels(texture, *handle);
				texture->SetStatus(ImTextureStatus_OK);
			}
			else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0)
			{
				nvrhi::TextureHandle* handle = (nvrhi::TextureHandle*) texture->BackendUserData;
				delete handle; // NVRHI keeps it alive until the GPU is done with it
				texture->BackendUserData = nullptr;
				texture->SetTexID(ImTextureID_Invalid);
				texture->SetStatus(ImTextureStatus_Destroyed);
			}
		}

		nvrhi::IGraphicsPipeline* GetPipeline(nvrhi::IFramebuffer* framebuffer)
		{
			const nvrhi::FramebufferInfoEx& framebufferInfo = framebuffer->getFramebufferInfo();
			nvrhi::GraphicsPipelineHandle& pipeline = state->pipelines[framebufferInfo.colorFormats[0]];
			if (pipeline)
				return pipeline;

			nvrhi::GraphicsPipelineDesc desc;
			desc.VS = state->vertexShader;
			desc.PS = state->fragmentShader;
			desc.inputLayout = state->inputLayout;
			desc.bindingLayouts = { state->bindingLayout };
			desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
			desc.renderState.rasterState.scissorEnable = true;
			desc.renderState.depthStencilState.depthTestEnable = false;
			desc.renderState.depthStencilState.depthWriteEnable = false;
			desc.renderState.blendState.targets[0].setBlendEnable(true)
				.setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
			pipeline = Nvrhi::GetDevice()->createGraphicsPipeline(desc, framebufferInfo);
			return pipeline;
		}

		nvrhi::IBindingSet* GetBindingSet(nvrhi::ITexture* texture)
		{
			nvrhi::BindingSetHandle& bindingSet = state->bindingSets[texture];
			if (!bindingSet)
			{
				bindingSet = Nvrhi::GetDevice()->createBindingSet(nvrhi::BindingSetDesc()
					.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(PushConstants)))
					.addItem(nvrhi::BindingSetItem::Texture_SRV(0, texture))
					.addItem(nvrhi::BindingSetItem::Sampler(1, state->sampler)), state->bindingLayout);
			}
			return bindingSet;
		}

		void EnsureBufferSize(nvrhi::BufferHandle& buffer, size_t byteSize, bool isIndexBuffer)
		{
			if (buffer && buffer->getDesc().byteSize >= byteSize)
				return;
			size_t newSize = 4096;
			while (newSize < byteSize)
				newSize *= 2;
			buffer = Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
				.setByteSize(newSize)
				.setIsVertexBuffer(!isIndexBuffer)
				.setIsIndexBuffer(isIndexBuffer)
				.setInitialState(isIndexBuffer ? nvrhi::ResourceStates::IndexBuffer : nvrhi::ResourceStates::VertexBuffer)
				.setKeepInitialState(true)
				.setDebugName(isIndexBuffer ? "ImGui indices" : "ImGui vertices"));
		}
	}
}

bool sf::Renderer::Nvrhi::ImGuiRenderer::Initialize()
{
	assert(state == nullptr);
	state = new State();
	nvrhi::IDevice* device = Nvrhi::GetDevice();

	state->vertexShader = Nvrhi::CreateShader(nvrhi::ShaderType::Vertex, vertexShaderSource, "ImGui vertex shader");
	state->fragmentShader = Nvrhi::CreateShader(nvrhi::ShaderType::Pixel, fragmentShaderSource, "ImGui fragment shader");
	if (!state->vertexShader || !state->fragmentShader)
		return false;

	nvrhi::VertexAttributeDesc attributes[] = {
		nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(ImDrawVert, pos)).setElementStride(sizeof(ImDrawVert)),
		nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(ImDrawVert, uv)).setElementStride(sizeof(ImDrawVert)),
		nvrhi::VertexAttributeDesc().setName("COLOR").setFormat(nvrhi::Format::RGBA8_UNORM).setOffset(offsetof(ImDrawVert, col)).setElementStride(sizeof(ImDrawVert)),
	};
	state->inputLayout = device->createInputLayout(attributes, 3, state->vertexShader);

	state->bindingLayout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
		.setVisibility(nvrhi::ShaderType::All)
		.setRegisterSpaceAndDescriptorSet(0)
		.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
		.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PushConstants)))
		.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
		.addItem(nvrhi::BindingLayoutItem::Sampler(1)));

	state->sampler = device->createSampler(nvrhi::SamplerDesc()
		.setAllFilters(true)
		.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));

	ImGuiIO& io = ImGui::GetIO();
	io.BackendRendererName = "sf_nvrhi";
	io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	return true;
}

void sf::Renderer::Nvrhi::ImGuiRenderer::Shutdown()
{
	if (state == nullptr)
		return;
	Nvrhi::GetDevice()->waitForIdle();
	for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
	{
		if (texture->RefCount != 1 || texture->BackendUserData == nullptr)
			continue;
		delete (nvrhi::TextureHandle*) texture->BackendUserData;
		texture->BackendUserData = nullptr;
		texture->SetTexID(ImTextureID_Invalid);
		texture->SetStatus(ImTextureStatus_Destroyed);
	}
	ImGuiIO& io = ImGui::GetIO();
	io.BackendRendererName = nullptr;
	io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
	delete state;
	state = nullptr;
}

void sf::Renderer::Nvrhi::ImGuiRenderer::Render(ImDrawData* drawData, nvrhi::IFramebuffer* framebuffer)
{
	/* Binding sets keep their textures alive, so they are only cached for one frame */
	state->bindingSets.clear();

	if (drawData->Textures != nullptr)
		for (ImTextureData* texture : *drawData->Textures)
			if (texture->Status != ImTextureStatus_OK)
				UpdateTexture(texture);

	int framebufferWidth = (int) (drawData->DisplaySize.x * drawData->FramebufferScale.x);
	int framebufferHeight = (int) (drawData->DisplaySize.y * drawData->FramebufferScale.y);
	if (framebufferWidth <= 0 || framebufferHeight <= 0 || drawData->TotalVtxCount == 0)
		return;

	state->vertices.clear();
	state->indices.clear();
	for (const ImDrawList* drawList : drawData->CmdLists)
	{
		state->vertices.insert(state->vertices.end(), drawList->VtxBuffer.begin(), drawList->VtxBuffer.end());
		state->indices.insert(state->indices.end(), drawList->IdxBuffer.begin(), drawList->IdxBuffer.end());
	}
	nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
	EnsureBufferSize(state->vertexBuffer, state->vertices.size() * sizeof(ImDrawVert), false);
	EnsureBufferSize(state->indexBuffer, state->indices.size() * sizeof(ImDrawIdx), true);
	commandList->writeBuffer(state->vertexBuffer, state->vertices.data(), state->vertices.size() * sizeof(ImDrawVert));
	commandList->writeBuffer(state->indexBuffer, state->indices.data(), state->indices.size() * sizeof(ImDrawIdx));

	/* NVRHI flips the viewport so clip space y points up, while ImGui y points down */
	PushConstants pushConstants;
	pushConstants.scale[0] = 2.0f / drawData->DisplaySize.x;
	pushConstants.scale[1] = -2.0f / drawData->DisplaySize.y;
	pushConstants.translate[0] = -1.0f - drawData->DisplayPos.x * pushConstants.scale[0];
	pushConstants.translate[1] = 1.0f - drawData->DisplayPos.y * pushConstants.scale[1];

	nvrhi::GraphicsState graphicsState;
	graphicsState.pipeline = GetPipeline(framebuffer);
	graphicsState.framebuffer = framebuffer;
	graphicsState.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(state->vertexBuffer).setSlot(0).setOffset(0) };
	graphicsState.indexBuffer = nvrhi::IndexBufferBinding()
		.setBuffer(state->indexBuffer)
		.setFormat(sizeof(ImDrawIdx) == 2 ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT)
		.setOffset(0);
	nvrhi::Viewport viewport(0.0f, (float) framebufferWidth, 0.0f, (float) framebufferHeight, 0.0f, 1.0f);

	ImVec2 clipOffset = drawData->DisplayPos;
	ImVec2 clipScale = drawData->FramebufferScale;
	uint32_t globalVertexOffset = 0;
	uint32_t globalIndexOffset = 0;
	for (const ImDrawList* drawList : drawData->CmdLists)
	{
		for (const ImDrawCmd& command : drawList->CmdBuffer)
		{
			if (command.UserCallback != nullptr)
			{
				if (command.UserCallback != ImDrawCallback_ResetRenderState)
					command.UserCallback(drawList, &command);
				continue;
			}
			ImVec2 clipMin((command.ClipRect.x - clipOffset.x) * clipScale.x, (command.ClipRect.y - clipOffset.y) * clipScale.y);
			ImVec2 clipMax((command.ClipRect.z - clipOffset.x) * clipScale.x, (command.ClipRect.w - clipOffset.y) * clipScale.y);
			clipMin.x = clipMin.x < 0.0f ? 0.0f : clipMin.x;
			clipMin.y = clipMin.y < 0.0f ? 0.0f : clipMin.y;
			clipMax.x = clipMax.x > (float) framebufferWidth ? (float) framebufferWidth : clipMax.x;
			clipMax.y = clipMax.y > (float) framebufferHeight ? (float) framebufferHeight : clipMax.y;
			if (clipMax.x <= clipMin.x || clipMax.y <= clipMin.y)
				continue;

			nvrhi::ITexture* texture = (nvrhi::ITexture*) (uintptr_t) command.GetTexID();
			if (texture == nullptr)
				continue;
			graphicsState.bindings = { GetBindingSet(texture) };
			graphicsState.viewport = nvrhi::ViewportState()
				.addViewport(viewport)
				.addScissorRect(nvrhi::Rect((int) clipMin.x, (int) clipMax.x, (int) clipMin.y, (int) clipMax.y));
			commandList->setGraphicsState(graphicsState);
			commandList->setPushConstants(&pushConstants, sizeof(pushConstants));
			commandList->drawIndexed(nvrhi::DrawArguments()
				.setVertexCount(command.ElemCount)
				.setStartIndexLocation(command.IdxOffset + globalIndexOffset)
				.setStartVertexLocation(command.VtxOffset + globalVertexOffset));
		}
		globalVertexOffset += drawList->VtxBuffer.Size;
		globalIndexOffset += drawList->IdxBuffer.Size;
	}
}
