#include <Renderer/Renderer.h>
#include <Renderer/Backend.h>

#include <assert.h>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

#include <Material.h>
#include <Bitmap.h>

#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiShader.h>
#include <Renderer/Nvrhi/NvrhiMaterial.h>
#include <Renderer/Nvrhi/NvrhiTexture.h>
#include <Renderer/Nvrhi/NvrhiIbl.h>
#include <Renderer/Nvrhi/NvrhiVector.h>

/* Every draw writes SharedGpuData, this bounds the number of draws per frame */
#define SHARED_BUFFER_MAX_VERSIONS 65536

namespace sf::Renderer
{
	SharedGpuData uploadedSharedGpuData;
	uint64_t sharedGpuDataUploadFrameIndex = 0;

	/* OpenGL clip space depth goes from -1 to 1, Vulkan from 0 to 1 */
	const glm::mat4 clipSpaceDepthCorrection = glm::mat4(
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.5f, 0.0f,
		0.0f, 0.0f, 0.5f, 1.0f);

	struct MeshGpuData
	{
		nvrhi::BufferHandle vertexBuffer;
		nvrhi::BufferHandle indexBuffer;
	};

	struct SkeletonGpuData
	{
		nvrhi::BufferHandle skinningBuffer;
		nvrhi::BindingSetHandle rendererBindingSet;
	};

	/* Materials owned by the renderer instead of the game */
	struct InternalMaterial
	{
		Material material;
		NvrhiMaterial* gpuMaterial = nullptr;
		bool failed = false;
	};

	/* The environment cubemap goes after the RendererUniformData entries in GpuState::rendererTextures */
	constexpr uint32_t SkyboxRendererTexture = 3;

	Bitmap pendingEnvironment;
	DataType pendingEnvironmentDataType;

	/* Everything holding NVRHI handles lives here so it is released before the device */
	struct GpuState
	{
		nvrhi::BindingLayoutHandle rendererLayout;
		nvrhi::BufferHandle sharedBuffer;
		nvrhi::BufferHandle emptySkinningBuffer;
		nvrhi::BindingSetHandle rendererBindingSet;
		nvrhi::SamplerHandle sampler;
		nvrhi::TextureHandle blackTextures[4];
		std::vector<nvrhi::ITexture*> rendererTextures;

		std::unordered_map<const MeshData*, MeshGpuData> meshes;
		std::unordered_map<const SkeletonData*, SkeletonGpuData> skeletons;
		std::unordered_map<uint32_t, nvrhi::BufferHandle> particleBuffers; // by ParticleSystem::id
		std::unordered_map<const Material*, std::unordered_map<uint64_t, NvrhiMaterial*>> materials;
		std::unordered_map<const Bitmap*, nvrhi::TextureHandle> bitmapTextures; // one per bitmap for all the materials, sprites and billboards

		InternalMaterial lineMaterial;
		nvrhi::BufferHandle lineBuffer;

		Nvrhi::Environment environment;
		InternalMaterial skyboxMaterial;
		nvrhi::BufferHandle skyboxVertexBuffer;

		InternalMaterial spriteMaterial;
		nvrhi::BufferHandle spriteVertexBuffer;
		nvrhi::BufferHandle spriteIndexBuffer;
		nvrhi::SamplerHandle clampSampler;

		InternalMaterial billboardMaterial;
		nvrhi::SamplerHandle trilinearSampler;

		InternalMaterial clearMaterial;
		nvrhi::BufferHandle clearVertexBuffer;

		Nvrhi::Surface* surface = nullptr;
		nvrhi::Viewport viewport;
		NvrhiStencilMode stencilMode = NvrhiStencilMode::None;
	};
	GpuState* gpu = nullptr;

	void UploadSharedGpuData()
	{
		const SharedGpuData& sharedGpuData = GetSharedGpuData();
		if (sharedGpuDataUploadFrameIndex == Nvrhi::GetFrameIndex() && memcmp(&uploadedSharedGpuData, &sharedGpuData, sizeof(SharedGpuData)) == 0)
			return;
		Nvrhi::GetCommandList()->writeBuffer(gpu->sharedBuffer, &sharedGpuData, sizeof(SharedGpuData));
		uploadedSharedGpuData = sharedGpuData;
		sharedGpuDataUploadFrameIndex = Nvrhi::GetFrameIndex();
	}

	Buffer::Layout positionColorVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::Color
	});
	Buffer::Layout positionVertexLayout = Buffer::Layout({
		Buffer::Component::Position
	});

	std::unordered_set<std::string> reportedUnsupportedFeatures;
	void ReportUnsupported(const std::string& feature)
	{
		if (reportedUnsupportedFeatures.insert(feature).second)
			std::cout << "[Renderer] " << feature << " not supported by the NVRHI backend yet, skipping" << std::endl;
	}

	NvrhiMaterialResources GetMaterialResources(nvrhi::ISampler* sampler = nullptr)
	{
		NvrhiMaterialResources resources;
		resources.sampler = sampler != nullptr ? sampler : gpu->sampler.Get();
		resources.rendererSampler = gpu->clampSampler;
		for (uint32_t i = 0; i < 4; i++)
			resources.blackTextures[i] = gpu->blackTextures[i];
		resources.rendererTextures = &gpu->rendererTextures;
		resources.bitmapTextures = &gpu->bitmapTextures;
		return resources;
	}

	/* Resources that need the command list are created in the first frame */
	void CreateFrameResources()
	{
		if (gpu->blackTextures[0])
			return;
		gpu->blackTextures[(uint32_t) Nvrhi::TextureDimension::Texture2D] = Nvrhi::CreateBlackTexture(Nvrhi::TextureDimension::Texture2D);
		gpu->blackTextures[(uint32_t) Nvrhi::TextureDimension::Texture3D] = Nvrhi::CreateBlackTexture(Nvrhi::TextureDimension::Texture3D);
		gpu->blackTextures[(uint32_t) Nvrhi::TextureDimension::TextureCube] = Nvrhi::CreateBlackTexture(Nvrhi::TextureDimension::TextureCube);
		gpu->blackTextures[(uint32_t) Nvrhi::TextureDimension::Texture2DArray] = Nvrhi::CreateBlackTexture(Nvrhi::TextureDimension::Texture2DArray);
	}

	MeshGpuData& GetOrCreateMeshGpuData(const MeshData* mesh)
	{
		std::unordered_map<const MeshData*, MeshGpuData>::iterator it = gpu->meshes.find(mesh);
		if (it != gpu->meshes.end())
			return it->second;

		nvrhi::IDevice* device = Nvrhi::GetDevice();
		nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
		MeshGpuData& meshGpuData = gpu->meshes[mesh];
		uint32_t vertexBufferSize = mesh->vertexCount * mesh->vertexBufferLayout.GetSize();
		meshGpuData.vertexBuffer = device->createBuffer(nvrhi::BufferDesc()
			.setByteSize(vertexBufferSize)
			.setIsVertexBuffer(true)
			.setInitialState(nvrhi::ResourceStates::VertexBuffer)
			.setKeepInitialState(true)
			.setDebugName("Mesh vertices"));
		commandList->writeBuffer(meshGpuData.vertexBuffer, mesh->vertexBuffer, vertexBufferSize);
		meshGpuData.indexBuffer = device->createBuffer(nvrhi::BufferDesc()
			.setByteSize(mesh->indexCount * sizeof(uint32_t))
			.setIsIndexBuffer(true)
			.setInitialState(nvrhi::ResourceStates::IndexBuffer)
			.setKeepInitialState(true)
			.setDebugName("Mesh indices"));
		commandList->writeBuffer(meshGpuData.indexBuffer, mesh->indexBuffer, mesh->indexCount * sizeof(uint32_t));
		return meshGpuData;
	}

	NvrhiMaterial* GetOrCreateMaterial(const Material* material, const ShaderVariant& variant)
	{
		assert(material != nullptr);
		uint64_t secondKey = variant.GetKey();
		std::unordered_map<uint64_t, NvrhiMaterial*>& perVariant = gpu->materials[material];
		std::unordered_map<uint64_t, NvrhiMaterial*>::iterator it = perVariant.find(secondKey);
		if (it != perVariant.end())
			return it->second;

		NvrhiMaterial* newMaterial = new NvrhiMaterial();
		if (!newMaterial->Create(material, variant))
		{
			/* Remember the failure so the shader is not compiled again every frame */
			delete newMaterial;
			newMaterial = nullptr;
		}
		perVariant[secondKey] = newMaterial;
		return newMaterial;
	}

	NvrhiMaterial* GetInternalMaterial(InternalMaterial& internalMaterial, Buffer::Layout vertexBufferLayout)
	{
		if (internalMaterial.gpuMaterial != nullptr || internalMaterial.failed)
			return internalMaterial.gpuMaterial;
		internalMaterial.gpuMaterial = new NvrhiMaterial();
		if (!internalMaterial.gpuMaterial->Create(&internalMaterial.material, { vertexBufferLayout }))
		{
			delete internalMaterial.gpuMaterial;
			internalMaterial.gpuMaterial = nullptr;
			internalMaterial.failed = true;
		}
		return internalMaterial.gpuMaterial;
	}

	void DeleteInternalMaterial(InternalMaterial& internalMaterial)
	{
		if (internalMaterial.gpuMaterial == nullptr)
			return;
		internalMaterial.gpuMaterial->Delete();
		delete internalMaterial.gpuMaterial;
		internalMaterial.gpuMaterial = nullptr;
	}

	nvrhi::BufferHandle CreateVertexBuffer(size_t byteSize, const char* debugName)
	{
		return Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
			.setByteSize(byteSize)
			.setIsVertexBuffer(true)
			.setInitialState(nvrhi::ResourceStates::VertexBuffer)
			.setKeepInitialState(true)
			.setDebugName(debugName));
	}

	/* Draws geometry that is not a MeshData, like debug lines, the skybox and sprites,
	overwriteDepth writes the fragment depth ignoring what is already there,
	depthTest hides the geometry behind closer geometry without writing depth, for transparent draws */
	void DrawInternal(NvrhiMaterial* material, nvrhi::IBuffer* vertexBuffer, nvrhi::IBuffer* indexBuffer, uint32_t count,
		nvrhi::PrimitiveType primitiveType, const NvrhiMaterialResources& resources, const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr,
		bool overwriteDepth = false, bool depthTest = false)
	{
		nvrhi::GraphicsState state;
		state.pipeline = material->GetPipeline(gpu->surface->framebuffer->getFramebufferInfo(), gpu->rendererLayout, primitiveType,
			overwriteDepth || depthTest, overwriteDepth, overwriteDepth ? nvrhi::ComparisonFunc::Always : nvrhi::ComparisonFunc::LessOrEqual, gpu->stencilMode);
		if (state.pipeline == nullptr)
			return;
		state.framebuffer = gpu->surface->framebuffer;
		state.viewport.addViewportAndScissorRect(gpu->viewport);
		state.bindings.push_back(gpu->rendererBindingSet);
		material->Bind(state.bindings, resources, uniformOverrides);
		state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(vertexBuffer).setSlot(0).setOffset(0) };
		if (indexBuffer != nullptr)
			state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(indexBuffer).setFormat(nvrhi::Format::R32_UINT).setOffset(0);

		nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
		UploadSharedGpuData();
		commandList->setGraphicsState(state);
		if (indexBuffer != nullptr)
			commandList->drawIndexed(nvrhi::DrawArguments().setVertexCount(count));
		else
			commandList->draw(nvrhi::DrawArguments().setVertexCount(count));
	}

	/* One quad rewritten for every sprite and bitmap billboard */
	void CreateSpriteBuffers()
	{
		if (gpu->spriteVertexBuffer)
			return;
		gpu->spriteVertexBuffer = CreateVertexBuffer(4 * GetQuadVertexLayout().GetSize(), "Sprite vertices");
		const uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
		gpu->spriteIndexBuffer = Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
			.setByteSize(sizeof(indices))
			.setIsIndexBuffer(true)
			.setInitialState(nvrhi::ResourceStates::IndexBuffer)
			.setKeepInitialState(true)
			.setDebugName("Sprite indices"));
		Nvrhi::GetCommandList()->writeBuffer(gpu->spriteIndexBuffer, indices, sizeof(indices));
	}

	/* Clears only the render target rectangle, NVRHI can only clear whole textures */
	void DrawClearQuad(const glm::vec4& clearColor, bool clearDepth)
	{
		if (gpu->clearMaterial.material.vertShaderFilePath.empty())
		{
			gpu->clearMaterial.material.vertShaderFilePath = "assets/shaders/clear.vert";
			gpu->clearMaterial.material.fragShaderFilePath = "assets/shaders/clear.frag";
			gpu->clearMaterial.material.isDoubleSided = true;
			gpu->clearMaterial.material.blendMode = MaterialBlendMode::None;
		}
		NvrhiMaterial* material = GetInternalMaterial(gpu->clearMaterial, positionVertexLayout);
		if (material == nullptr)
			return;

		if (!gpu->clearVertexBuffer)
		{
			/* One triangle covering the whole viewport, the scissor rect cuts it */
			const glm::vec3 vertices[3] = { { -1.0f, -1.0f, 0.0f }, { 3.0f, -1.0f, 0.0f }, { -1.0f, 3.0f, 0.0f } };
			gpu->clearVertexBuffer = CreateVertexBuffer(sizeof(vertices), "Clear vertices");
			Nvrhi::GetCommandList()->writeBuffer(gpu->clearVertexBuffer, vertices, sizeof(vertices));
		}

		material->SetUniform("clearColor", &clearColor[0], 4);
		DrawInternal(material, gpu->clearVertexBuffer, nullptr, 3, nvrhi::PrimitiveType::TriangleList, GetMaterialResources(), nullptr, clearDepth);
	}

	Nvrhi::VectorTarget GetVectorTarget(const glm::vec2& renderTargetSize)
	{
		return { gpu->surface->framebuffer, gpu->viewport, renderTargetSize };
	}

	/* Bake targets are surfaces, their id is the surface id */
	std::unordered_map<uint32_t, glm::uvec2> bakeTargetSizes;
	bool bakeOpenedOffscreenWork = false;
	/* The frame's state DrawBakeMesh puts back */
	Nvrhi::Surface* frameSurface = nullptr;
	nvrhi::Viewport frameViewport;
	NvrhiStencilMode frameStencilMode = NvrhiStencilMode::None;

	Nvrhi::Surface* GetBakeSurface(uint32_t bakeTargetId)
	{
		std::unordered_map<uint32_t, glm::uvec2>::iterator it = bakeTargetSizes.find(bakeTargetId);
		assert(it != bakeTargetSizes.end());
		return Nvrhi::GetSurface(bakeTargetId, it->second);
	}
}

bool sf::Renderer::Backend::Initialize(const Window& window, const Game::InitData& gameInitData)
{
	Nvrhi::InitializeShaderCompiler();
	if (!Nvrhi::Initialize(window, gameInitData.msaaCount))
	{
		std::cout << "[Renderer] Failed to initialize NVRHI" << std::endl;
		return false;
	}

	gpu = new GpuState();
	nvrhi::IDevice* device = Nvrhi::GetDevice();
	gpu->rendererLayout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
		.setVisibility(nvrhi::ShaderType::All)
		.setRegisterSpaceAndDescriptorSet(Nvrhi::RendererDescriptorSet)
		.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
		.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
		.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1)));
	gpu->sharedBuffer = device->createBuffer(nvrhi::BufferDesc()
		.setByteSize((sizeof(SharedGpuData) + 15) & ~15)
		.setIsConstantBuffer(true)
		.setIsVolatile(true)
		.setMaxVersions(SHARED_BUFFER_MAX_VERSIONS)
		.setDebugName("SharedGpuData"));
	gpu->emptySkinningBuffer = device->createBuffer(nvrhi::BufferDesc()
		.setByteSize(sizeof(glm::mat4))
		.setStructStride(sizeof(glm::mat4))
		.setInitialState(nvrhi::ResourceStates::ShaderResource)
		.setKeepInitialState(true)
		.setDebugName("Empty skinning matrices"));
	gpu->rendererBindingSet = device->createBindingSet(nvrhi::BindingSetDesc()
		.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, gpu->sharedBuffer))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, gpu->emptySkinningBuffer)), gpu->rendererLayout);
	gpu->sampler = device->createSampler(nvrhi::SamplerDesc()
		.setAllFilters(true)
		.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));
	gpu->clampSampler = device->createSampler(nvrhi::SamplerDesc()
		.setAllFilters(true)
		.setAllAddressModes(nvrhi::SamplerAddressMode::ClampToEdge));
	/* Linear between texels and between mip levels */
	gpu->trilinearSampler = device->createSampler(nvrhi::SamplerDesc()
		.setMinFilter(true)
		.setMagFilter(true)
		.setMipFilter(true)
		.setAllAddressModes(nvrhi::SamplerAddressMode::ClampToEdge));
	/* Until SetEnvironment, materials sample black like an unbound texture in OpenGL */
	gpu->rendererTextures.assign(SkyboxRendererTexture + 1, nullptr);
	return true;
}

bool sf::Renderer::Backend::BeginFramebuffer(const Framebuffer& framebuffer)
{
	if (!Nvrhi::IsFrameActive())
		return false;
	CreateFrameResources();
	if (pendingEnvironment.buffer != nullptr)
	{
		if (Nvrhi::GenerateEnvironment(pendingEnvironment, pendingEnvironmentDataType, gpu->environment))
		{
			gpu->rendererTextures[(uint32_t) RendererUniformData::IrradianceMap] = gpu->environment.irradiance;
			gpu->rendererTextures[(uint32_t) RendererUniformData::PrefilterMap] = gpu->environment.prefilter;
			gpu->rendererTextures[(uint32_t) RendererUniformData::BrdfLUT] = gpu->environment.brdfLut;
			gpu->rendererTextures[SkyboxRendererTexture] = gpu->environment.cubemap;
			/* Releases the previous environment */
			for (std::pair<const Material* const, std::unordered_map<uint64_t, NvrhiMaterial*>>& pair : gpu->materials)
				for (std::pair<const uint64_t, NvrhiMaterial*>& p : pair.second)
					if (p.second != nullptr)
						p.second->ClearBindingSets();
			if (gpu->skyboxMaterial.gpuMaterial != nullptr)
				gpu->skyboxMaterial.gpuMaterial->ClearBindingSets();
		}
		pendingEnvironment.Destroy();
	}
	gpu->surface = Nvrhi::GetSurface(*framebuffer.id, *framebuffer.size);
	return gpu->surface != nullptr;
}

void sf::Renderer::Backend::EndFramebuffer(const Framebuffer& framebuffer)
{
	Nvrhi::ResolveSurface(*framebuffer.id);
	gpu->surface = nullptr;
}

void sf::Renderer::Backend::SetViewport(const RenderTarget& renderTarget, const glm::uvec2& topLeft, const glm::uvec2& bottomRight)
{
	/* glViewport measures y from the bottom, NVRHI from the top */
	float framebufferHeight = (float) renderTarget.framebuffer.size->y;
	gpu->viewport = nvrhi::Viewport(
		(float) topLeft.x, (float) bottomRight.x,
		framebufferHeight - (float) bottomRight.y, framebufferHeight - (float) topLeft.y,
		0.0f, 1.0f);
}

void sf::Renderer::Backend::Clear(const RenderTarget& renderTarget, bool clearDepth)
{
	if (gpu->surface == nullptr)
		return;
	const glm::uvec2& framebufferSize = *renderTarget.framebuffer.size;
	if (gpu->viewport.minX > 0.0f || gpu->viewport.minY > 0.0f ||
		gpu->viewport.maxX < (float) framebufferSize.x || gpu->viewport.maxY < (float) framebufferSize.y)
	{
		/* Like glClear with the scissor test, only the render target rectangle */
		DrawClearQuad(glm::vec4(renderTarget.clearColor, 1.0f), clearDepth && gpu->surface->depth);
		return;
	}
	nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
	commandList->clearTextureFloat(gpu->surface->color, nvrhi::AllSubresources,
		nvrhi::Color(renderTarget.clearColor.r, renderTarget.clearColor.g, renderTarget.clearColor.b, 1.0f));
	if (clearDepth && gpu->surface->depth)
		commandList->clearDepthStencilTexture(gpu->surface->depth, nvrhi::AllSubresources, true, 1.0f, false, 0);
}

bool sf::Renderer::Backend::CanMaskRenderTargets(const RenderTarget& renderTarget)
{
	return gpu->surface->depth != nullptr;
}

void sf::Renderer::Backend::ClearStencil()
{
	Nvrhi::GetCommandList()->clearDepthStencilTexture(gpu->surface->depth, nvrhi::AllSubresources, false, 1.0f, true, 0);
}

void sf::Renderer::Backend::WriteStencilMask()
{
	/* The clear quad covers the whole render target, WriteMask turns off its color and depth writes */
	gpu->stencilMode = NvrhiStencilMode::WriteMask;
	DrawClearQuad(glm::vec4(0.0f), false);
}

void sf::Renderer::Backend::SetStencilMode(StencilMode stencilMode)
{
	gpu->stencilMode = stencilMode == StencilMode::SkipMasked ? NvrhiStencilMode::SkipMasked : NvrhiStencilMode::None;
}

void sf::Renderer::Backend::BeginScreenSpace()
{
}

glm::mat4 sf::Renderer::Backend::GetClipSpaceCorrection()
{
	return clipSpaceDepthCorrection;
}

void sf::Renderer::Backend::DrawSkybox(const glm::mat4& cameraView, const glm::mat4& cameraProjection)
{
	if (!gpu->environment.cubemap || gpu->surface == nullptr)
		return;
	if (gpu->skyboxMaterial.material.vertShaderFilePath.empty())
	{
		gpu->skyboxMaterial.material.vertShaderFilePath = "assets/shaders/skybox.vert";
		gpu->skyboxMaterial.material.fragShaderFilePath = "assets/shaders/skyboxHdr.frag";
		gpu->skyboxMaterial.material.isDoubleSided = true;
		gpu->skyboxMaterial.material.rendererUniforms["skybox"] = { DataType::cubemap, (RendererUniformData) SkyboxRendererTexture };
	}
	NvrhiMaterial* material = GetInternalMaterial(gpu->skyboxMaterial, positionVertexLayout);
	if (material == nullptr)
		return;

	if (!gpu->skyboxVertexBuffer)
	{
		/* Two triangles per face of a cube from -1 to 1, the winding does not matter since it is double sided */
		std::vector<glm::vec3> vertices;
		for (uint32_t axis = 0; axis < 3; axis++)
		{
			for (float side : { -1.0f, 1.0f })
			{
				glm::vec3 corners[4];
				for (uint32_t i = 0; i < 4; i++)
				{
					corners[i][axis] = side;
					corners[i][(axis + 1) % 3] = (i & 1) ? 1.0f : -1.0f;
					corners[i][(axis + 2) % 3] = (i & 2) ? 1.0f : -1.0f;
				}
				vertices.insert(vertices.end(), { corners[0], corners[1], corners[3], corners[0], corners[3], corners[2] });
			}
		}
		gpu->skyboxVertexBuffer = CreateVertexBuffer(vertices.size() * sizeof(glm::vec3), "Skybox vertices");
		Nvrhi::GetCommandList()->writeBuffer(gpu->skyboxVertexBuffer, vertices.data(), vertices.size() * sizeof(glm::vec3));
	}

	glm::mat4 fixedViewMatrix = glm::mat4(glm::mat3(cameraView));
	glm::mat4 projectionMatrix = clipSpaceDepthCorrection * cameraProjection;
	material->SetUniform("view", &fixedViewMatrix[0][0], 16);
	material->SetUniform("projection", &projectionMatrix[0][0], 16);
	DrawInternal(material, gpu->skyboxVertexBuffer, nullptr, 36, nvrhi::PrimitiveType::TriangleList, GetMaterialResources());
}

void sf::Renderer::Backend::DrawPiece(const PieceDraw& draw)
{
	NvrhiMaterial* material = GetOrCreateMaterial(draw.material, { draw.meshData->vertexBufferLayout, draw.particleBufferLayout, draw.shaderPart });
	if (material == nullptr)
		return;
	const MeshGpuData& meshGpuData = GetOrCreateMeshGpuData(draw.meshData);

	nvrhi::IBindingSet* rendererBindingSet = gpu->rendererBindingSet;
	if (draw.skeletonData != nullptr)
	{
		assert(gpu->skeletons.find(draw.skeletonData) != gpu->skeletons.end());
		rendererBindingSet = gpu->skeletons[draw.skeletonData].rendererBindingSet;
		int32_t animate = draw.skeletonData->animate ? 1 : 0;
		material->SetUniform("animate", &animate);
	}
	nvrhi::IBuffer* particleBuffer = nullptr;
	if (draw.particleSystemId != ~0u)
	{
		particleBuffer = gpu->particleBuffers.at(draw.particleSystemId);
		material->SetUniform("PARTICLE_CYCLE_TIME", &draw.particleCycleTime);
		material->SetUniform("PARTICLE_LIFETIME", &draw.particleLifetime);
	}

	nvrhi::GraphicsState state;
	state.pipeline = material->GetPipeline(gpu->surface->framebuffer->getFramebufferInfo(), gpu->rendererLayout,
		nvrhi::PrimitiveType::TriangleList, true, draw.depthMode == DepthMode::Write,
		draw.depthMode == DepthMode::MatchExisting ? nvrhi::ComparisonFunc::Equal : nvrhi::ComparisonFunc::Less, gpu->stencilMode);
	if (state.pipeline == nullptr)
		return;
	state.framebuffer = gpu->surface->framebuffer;
	state.viewport.addViewportAndScissorRect(gpu->viewport);
	state.bindings.push_back(rendererBindingSet);
	material->Bind(state.bindings, GetMaterialResources(), draw.uniformOverrides, particleBuffer, draw.impostorUniforms);
	state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(meshGpuData.vertexBuffer).setSlot(0).setOffset(0) };
	state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(meshGpuData.indexBuffer).setFormat(nvrhi::Format::R32_UINT).setOffset(0);

	nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
	UploadSharedGpuData();
	commandList->setGraphicsState(state);
	commandList->drawIndexed(nvrhi::DrawArguments()
		.setVertexCount(draw.drawEnd - draw.drawStart)
		.setStartIndexLocation(draw.drawStart)
		.setInstanceCount(draw.instanceCount));
}

void sf::Renderer::Backend::DrawMeshShading(const Material* material)
{
	if (!Nvrhi::GetDevice()->queryFeatureSupport(nvrhi::Feature::Meshlets))
	{
		ReportUnsupported("Mesh shading without VK_EXT_mesh_shader");
		return;
	}
	NvrhiMaterial* materialToUse = GetOrCreateMaterial(material, {});
	if (materialToUse == nullptr)
		return;

	nvrhi::MeshletState state;
	state.pipeline = materialToUse->GetMeshletPipeline(gpu->surface->framebuffer->getFramebufferInfo(), gpu->rendererLayout, gpu->stencilMode);
	if (state.pipeline == nullptr)
		return;
	state.framebuffer = gpu->surface->framebuffer;
	state.viewport.addViewportAndScissorRect(gpu->viewport);
	state.bindings.push_back(gpu->rendererBindingSet);
	materialToUse->Bind(state.bindings, GetMaterialResources());

	nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
	UploadSharedGpuData();
	commandList->setMeshletState(state);
	commandList->dispatchMesh(material->meshWorkGroupCount);
}

void sf::Renderer::Backend::UpdateSkinningBuffer(const SkeletonData* skeletonData)
{
	uint32_t byteSize = skeletonData->GetBoneCount() * sizeof(Transform);
	SkeletonGpuData& skeletonGpuData = gpu->skeletons[skeletonData];
	if (!skeletonGpuData.skinningBuffer || skeletonGpuData.skinningBuffer->getDesc().byteSize != byteSize)
	{
		nvrhi::IDevice* device = Nvrhi::GetDevice();
		skeletonGpuData.skinningBuffer = device->createBuffer(nvrhi::BufferDesc()
			.setByteSize(byteSize)
			.setStructStride(sizeof(Transform))
			.setInitialState(nvrhi::ResourceStates::ShaderResource)
			.setKeepInitialState(true)
			.setDebugName("Skinning transforms"));
		skeletonGpuData.rendererBindingSet = device->createBindingSet(nvrhi::BindingSetDesc()
			.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, gpu->sharedBuffer))
			.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, skeletonGpuData.skinningBuffer)), gpu->rendererLayout);
	}
	Nvrhi::GetCommandList()->writeBuffer(skeletonGpuData.skinningBuffer, skeletonData->GetSkinningTransformBuffer(), byteSize);
}

void sf::Renderer::Backend::CreateParticleBuffer(uint32_t particleSystemId, const uint8_t* particles, uint32_t byteSize)
{
	nvrhi::BufferHandle buffer = Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
		.setByteSize(byteSize)
		.setStructStride(4)
		.setInitialState(nvrhi::ResourceStates::ShaderResource)
		.setKeepInitialState(true)
		.setDebugName("Particles"));
	Nvrhi::GetCommandList()->writeBuffer(buffer, particles, byteSize);
	gpu->particleBuffers[particleSystemId] = buffer;
}

void sf::Renderer::Backend::UpdateParticleBuffer(uint32_t particleSystemId, const uint8_t* data, uint32_t byteOffset, uint32_t byteSize)
{
	Nvrhi::GetCommandList()->writeBuffer(gpu->particleBuffers.at(particleSystemId), data, byteSize, byteOffset);
}

void sf::Renderer::Backend::DestroyParticleBuffer(uint32_t particleSystemId)
{
	std::unordered_map<uint32_t, nvrhi::BufferHandle>::iterator it = gpu->particleBuffers.find(particleSystemId);
	if (it == gpu->particleBuffers.end())
		return;
	/* Materials keep a binding set holding the buffer */
	for (std::pair<const Material* const, std::unordered_map<uint64_t, NvrhiMaterial*>>& pair : gpu->materials)
		for (std::pair<const uint64_t, NvrhiMaterial*>& p : pair.second)
			if (p.second != nullptr)
				p.second->ReleaseParticleBuffer(it->second);
	gpu->particleBuffers.erase(it);
}

void sf::Renderer::Backend::DrawBitmapQuad(const Bitmap* bitmap, const uint8_t* vertices, bool inWorld)
{
	InternalMaterial& internalMaterial = inWorld ? gpu->billboardMaterial : gpu->spriteMaterial;
	if (internalMaterial.material.vertShaderFilePath.empty())
	{
		internalMaterial.material.vertShaderFilePath = inWorld ? "assets/shaders/billboard.vert" : "assets/shaders/sprite.vert";
		internalMaterial.material.fragShaderFilePath = "assets/shaders/sprite.frag";
		internalMaterial.material.isDoubleSided = true;
		/* Materials default to no blending, bitmaps blend with their alpha like in the OpenGL backend */
		internalMaterial.material.blendMode = MaterialBlendMode::Alpha;
		internalMaterial.material.uniforms["bitmap"].dataType = DataType::bitmap;
		internalMaterial.material.uniforms["bitmap"].data.p = nullptr;
	}
	NvrhiMaterial* material = GetInternalMaterial(internalMaterial, GetQuadVertexLayout());
	if (material == nullptr)
		return;
	CreateSpriteBuffers();
	Nvrhi::GetCommandList()->writeBuffer(gpu->spriteVertexBuffer, vertices, 4 * GetQuadVertexLayout().GetSize());

	/* In world the bitmap gets mipmaps when it is uploaded, see CreateTextureFromBitmap */
	std::unordered_map<std::string, UniformData> uniformOverrides;
	uniformOverrides["bitmap"].p = bitmap;
	DrawInternal(material, gpu->spriteVertexBuffer, gpu->spriteIndexBuffer, 6, nvrhi::PrimitiveType::TriangleList,
		GetMaterialResources(inWorld ? gpu->trilinearSampler : gpu->clampSampler), &uniformOverrides, false, inWorld);
}

void sf::Renderer::Backend::DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const glm::vec2& renderTargetSize)
{
	Nvrhi::DrawVectorGraphic(vectorGraphic, topLeft, scale, GetVectorTarget(renderTargetSize));
}

void sf::Renderer::Backend::DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
	float pixelsPerUnit, const glm::mat4& worldToClip, const glm::vec2& renderTargetSize)
{
	Nvrhi::DrawVectorGraphicInWorld(vectorGraphic, topLeft, right, down, pixelsPerUnit, worldToClip, gpu->stencilMode, GetVectorTarget(renderTargetSize));
}

void sf::Renderer::Backend::DrawText(const Text& text, const glm::vec2& anchor, const glm::vec2& renderTargetSize)
{
	Nvrhi::DrawVectorText(text, anchor, GetVectorTarget(renderTargetSize));
}

void sf::Renderer::Backend::DrawDebugLines(const std::vector<Debug::LineVertex>& lines)
{
	if (gpu->lineMaterial.material.vertShaderFilePath.empty())
	{
		gpu->lineMaterial.material.vertShaderFilePath = "assets/shaders/drawLines.vert";
		gpu->lineMaterial.material.fragShaderFilePath = "assets/shaders/drawLines.frag";
		gpu->lineMaterial.material.isDoubleSided = true;
	}
	NvrhiMaterial* material = GetInternalMaterial(gpu->lineMaterial, positionColorVertexLayout);
	if (material == nullptr)
		return;

	size_t byteSize = lines.size() * sizeof(Debug::LineVertex);
	if (!gpu->lineBuffer || gpu->lineBuffer->getDesc().byteSize < byteSize)
	{
		size_t capacity = 4096;
		while (capacity < byteSize)
			capacity *= 2;
		gpu->lineBuffer = CreateVertexBuffer(capacity, "Debug lines");
	}
	Nvrhi::GetCommandList()->writeBuffer(gpu->lineBuffer, lines.data(), byteSize);
	DrawInternal(material, gpu->lineBuffer, nullptr, (uint32_t) lines.size(), nvrhi::PrimitiveType::LineList, GetMaterialResources());
}

void sf::Renderer::Backend::BeginBakeDraw(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize)
{
	frameSurface = gpu->surface;
	frameViewport = gpu->viewport;
	frameStencilMode = gpu->stencilMode;

	gpu->surface = GetBakeSurface(bakeTargetId);
	gpu->stencilMode = NvrhiStencilMode::None;
	gpu->viewport = nvrhi::Viewport(
		(float) viewportOffset.x, (float) (viewportOffset.x + viewportSize.x),
		(float) viewportOffset.y, (float) (viewportOffset.y + viewportSize.y),
		0.0f, 1.0f);
}

void sf::Renderer::Backend::EndBakeDraw()
{
	gpu->surface = frameSurface;
	gpu->viewport = frameViewport;
	gpu->stencilMode = frameStencilMode;
}

bool sf::Renderer::Backend::InvalidateMeshData(const MeshData& meshData)
{
	return gpu->meshes.erase(&meshData) > 0;
}

bool sf::Renderer::Backend::InvalidateSkeletonData(const SkeletonData& skeletonData)
{
	return gpu->skeletons.erase(&skeletonData) > 0;
}

bool sf::Renderer::Backend::InvalidateMaterial(const Material& material)
{
	std::unordered_map<const Material*, std::unordered_map<uint64_t, NvrhiMaterial*>>::iterator it = gpu->materials.find(&material);
	if (it == gpu->materials.end())
		return false;
	for (std::pair<const uint64_t, NvrhiMaterial*>& p : it->second)
	{
		if (p.second == nullptr)
			continue;
		p.second->Delete();
		delete p.second;
	}
	gpu->materials.erase(it);
	return true;
}

bool sf::Renderer::Backend::InvalidateBitmap(const Bitmap& bitmap)
{
	std::unordered_map<const Bitmap*, nvrhi::TextureHandle>::iterator it = gpu->bitmapTextures.find(&bitmap);
	if (it == gpu->bitmapTextures.end())
		return false;
	/* Materials keep binding sets holding the texture */
	for (std::pair<const Material* const, std::unordered_map<uint64_t, NvrhiMaterial*>>& pair : gpu->materials)
		for (std::pair<const uint64_t, NvrhiMaterial*>& p : pair.second)
			if (p.second != nullptr)
				p.second->ReleaseTexture(it->second);
	for (InternalMaterial* internalMaterial : { &gpu->spriteMaterial, &gpu->billboardMaterial })
		if (internalMaterial->gpuMaterial != nullptr)
			internalMaterial->gpuMaterial->ReleaseTexture(it->second);
	gpu->bitmapTextures.erase(it);
	return true;
}

void sf::Renderer::Backend::Terminate()
{
	if (gpu != nullptr)
	{
		Nvrhi::GetDevice()->waitForIdle();
		for (std::pair<const Material* const, std::unordered_map<uint64_t, NvrhiMaterial*>>& pair : gpu->materials)
		{
			for (std::pair<const uint64_t, NvrhiMaterial*>& p : pair.second)
			{
				if (p.second == nullptr)
					continue;
				p.second->Delete();
				delete p.second;
			}
		}
		DeleteInternalMaterial(gpu->lineMaterial);
		DeleteInternalMaterial(gpu->skyboxMaterial);
		DeleteInternalMaterial(gpu->spriteMaterial);
		DeleteInternalMaterial(gpu->billboardMaterial);
		DeleteInternalMaterial(gpu->clearMaterial);
		Nvrhi::TerminateVector();
		delete gpu;
		gpu = nullptr;
	}
	pendingEnvironment.Destroy();
	Nvrhi::Terminate();
	Nvrhi::TerminateShaderCompiler();
}

void sf::Renderer::BeginBake()
{
	/* During a frame the bake is recorded in the frame's command list, after what the frame uploaded so far */
	bakeOpenedOffscreenWork = !Nvrhi::IsFrameActive();
	if (bakeOpenedOffscreenWork)
		Nvrhi::BeginOffscreenWork();
	CreateFrameResources();
}

void sf::Renderer::EndBake()
{
	if (bakeOpenedOffscreenWork)
		Nvrhi::EndOffscreenWork();
	else
		Nvrhi::SubmitAndWait();
	bakeOpenedOffscreenWork = false;
}

uint32_t sf::Renderer::CreateBakeTarget(const glm::uvec2& size, uint32_t sampleCount)
{
	uint32_t bakeTargetId = Nvrhi::CreateSurface(sampleCount, true);
	bakeTargetSizes[bakeTargetId] = size;
	return bakeTargetId;
}

void sf::Renderer::DestroyBakeTarget(uint32_t bakeTargetId)
{
	Nvrhi::DestroySurface(bakeTargetId);
	bakeTargetSizes.erase(bakeTargetId);
}

void sf::Renderer::ClearBakeTarget(uint32_t bakeTargetId, const glm::vec4& color, bool clearDepth)
{
	Nvrhi::Surface* surface = GetBakeSurface(bakeTargetId);
	nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
	commandList->clearTextureFloat(surface->color, nvrhi::AllSubresources, nvrhi::Color(color.r, color.g, color.b, color.a));
	if (clearDepth)
		commandList->clearDepthStencilTexture(surface->depth, nvrhi::AllSubresources, true, 1.0f, true, 0);
}

void sf::Renderer::ReadBakeTarget(uint32_t bakeTargetId, Bitmap& outBitmap)
{
	Nvrhi::Surface* surface = GetBakeSurface(bakeTargetId);
	nvrhi::IDevice* device = Nvrhi::GetDevice();
	nvrhi::TextureDesc stagingDesc = nvrhi::TextureDesc()
		.setWidth(surface->size.x)
		.setHeight(surface->size.y)
		.setFormat(surface->color->getDesc().format)
		.setDebugName("Bake readback");
	nvrhi::StagingTextureHandle staging = device->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Read);

	bool frameActive = Nvrhi::IsFrameActive();
	if (!frameActive)
		Nvrhi::BeginOffscreenWork();
	/* Multisampled surfaces resolve into their single sampled copy */
	Nvrhi::ResolveSurface(bakeTargetId);
	Nvrhi::GetCommandList()->copyTexture(staging, nvrhi::TextureSlice(), Nvrhi::GetSurfaceDisplayTexture(bakeTargetId), nvrhi::TextureSlice());
	if (frameActive)
		Nvrhi::SubmitAndWait();
	else
		Nvrhi::EndOffscreenWork();

	outBitmap.Destroy();
	outBitmap.CreateSolid(DataType::u8, 4, surface->size.x, surface->size.y);
	size_t rowPitch = 0;
	const uint8_t* mapped = (const uint8_t*) device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch);
	assert(mapped != nullptr);
	/* The first row of the surface is the top of the image, bitmaps start from the bottom */
	uint32_t rowSize = surface->size.x * 4;
	for (uint32_t y = 0; y < surface->size.y; y++)
		memcpy(outBitmap.buffer + (surface->size.y - 1 - y) * rowSize, mapped + y * rowPitch, rowSize);
	device->unmapStagingTexture(staging);
}

void sf::Renderer::SetEnvironment(const std::string& hdrFilePath, DataType hdrDataType)
{
	std::cout << "[Renderer] Loading environment: " << hdrFilePath << std::endl;
	assert(hdrDataType == DataType::f16 || hdrDataType == DataType::f32);
	/*
	 * The file is loaded now like in the OpenGL backend, this also sets stb_image's global vertical flip
	 * which later image loads depend on. The GPU work waits for a frame's command list.
	 */
	pendingEnvironment.Destroy();
	pendingEnvironment.CreateFromFile(hdrFilePath, true, hdrDataType == DataType::f16);
	pendingEnvironmentDataType = hdrDataType;
}

void sf::Renderer::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	Nvrhi::InvalidateVectorGraphic(vectorGraphic);
}
