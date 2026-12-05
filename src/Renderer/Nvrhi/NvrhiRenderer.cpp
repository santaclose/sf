#include <Renderer/Renderer.h>
#include <Renderer/FrustumCulling.h>

#include <assert.h>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/norm.hpp>

#include <Components/Camera.h>
#include <Components/Collider.h>

#include <Material.h>
#include <Bitmap.h>
#include <Defaults.h>
#include <Impostor.h>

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
	Stats stats;

	glm::uvec2 currentViewportSize;
	std::vector<RenderTarget> renderTargets;
	uint32_t boundRenderTargetId = 0;

	struct SharedGpuData
	{
		glm::mat4 modelMatrix;
		glm::mat4 cameraMatrix;
		glm::vec3 cameraPosition;
		glm::vec2 renderTargetSize;
	};
	SharedGpuData sharedGpuData;
	SharedGpuData uploadedSharedGpuData;
	uint64_t sharedGpuDataUploadFrameIndex = 0;

	Debug::Config debugConfig;

	/* Billboards face the camera, set in BindCamera */
	glm::vec3 cameraRight, cameraUp, cameraForward;
	float cameraProjectionScaleY; // projection[1][1], pixels per world unit is this times half the viewport height, divided by the depth when perspective
	bool cameraIsPerspective;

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

	struct ParticleSystemData
	{
		float emissionTimer = 0.0f;
		float cycleCurrentTime = 0.0f;
		uint32_t currentParticle = 0;
		uint32_t particlesToWaitFor = 0;
		bool emitRequested = false; // emit can be true in frames between emissions
		std::vector<uint8_t> particles; // laid out as ParticleSystem::particleBufferLayout
		/* What the system last drew with, so invalidating either of them also drops this */
		const Material* material = nullptr;
		const MeshData* meshData = nullptr;
		nvrhi::BufferHandle buffer;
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
		std::unordered_map<uint32_t, ParticleSystemData> particleSystems; // by ParticleSystem::id
		std::unordered_map<const Material*, std::unordered_map<uint32_t, NvrhiMaterial*>> materials;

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
	Buffer::Layout positionUvVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::UV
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

	/* A particle buffer layout changes the shader, so it is part of the key */
	NvrhiMaterial* GetOrCreateMaterial(const Material* material, Buffer::Layout vertexBufferLayout, Buffer::Layout particleBufferLayout = 0u)
	{
		assert(material != nullptr);
		/* Component::MAX <= 16, so each layout fits in 16 bits */
		uint32_t secondKey = vertexBufferLayout.GetBitmask() | (particleBufferLayout.GetBitmask() << 16);
		std::unordered_map<uint32_t, NvrhiMaterial*>& perLayout = gpu->materials[material];
		std::unordered_map<uint32_t, NvrhiMaterial*>::iterator it = perLayout.find(secondKey);
		if (it != perLayout.end())
			return it->second;

		NvrhiMaterial* newMaterial = new NvrhiMaterial();
		if (!newMaterial->Create(material, vertexBufferLayout, particleBufferLayout))
		{
			/* Remember the failure so the shader is not compiled again every frame */
			delete newMaterial;
			newMaterial = nullptr;
		}
		perLayout[secondKey] = newMaterial;
		return newMaterial;
	}

	/* Erases the particle systems that last drew with this material or mesh, either can be null */
	void EraseParticleSystems(const Material* material, const MeshData* meshData)
	{
		std::unordered_map<uint32_t, ParticleSystemData>::iterator it = gpu->particleSystems.begin();
		while (it != gpu->particleSystems.end())
		{
			bool usesMaterial = material != nullptr && it->second.material == material;
			bool usesMeshData = meshData != nullptr && it->second.meshData == meshData;
			if (!usesMaterial && !usesMeshData)
			{
				it++;
				continue;
			}
			/* Materials keep a binding set holding the buffer */
			for (std::pair<const Material* const, std::unordered_map<uint32_t, NvrhiMaterial*>>& pair : gpu->materials)
				for (std::pair<const uint32_t, NvrhiMaterial*>& p : pair.second)
					if (p.second != nullptr)
						p.second->ReleaseParticleBuffer(it->second.buffer);
			it = gpu->particleSystems.erase(it);
		}
	}

	NvrhiMaterial* GetInternalMaterial(InternalMaterial& internalMaterial, Buffer::Layout vertexBufferLayout)
	{
		if (internalMaterial.gpuMaterial != nullptr || internalMaterial.failed)
			return internalMaterial.gpuMaterial;
		internalMaterial.gpuMaterial = new NvrhiMaterial();
		if (!internalMaterial.gpuMaterial->Create(&internalMaterial.material, vertexBufferLayout))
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
		gpu->spriteVertexBuffer = CreateVertexBuffer(4 * positionUvVertexLayout.GetSize(), "Sprite vertices");
		const uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
		gpu->spriteIndexBuffer = Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
			.setByteSize(sizeof(indices))
			.setIsIndexBuffer(true)
			.setInitialState(nvrhi::ResourceStates::IndexBuffer)
			.setKeepInitialState(true)
			.setDebugName("Sprite indices"));
		Nvrhi::GetCommandList()->writeBuffer(gpu->spriteIndexBuffer, indices, sizeof(indices));
	}

	bool IsBillboardVisible(const glm::vec3& center, float size)
	{
		Sphere boundingSphere;
		boundingSphere.center = center;
		boundingSphere.radius = size;
		return FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition);
	}

	float GetCameraDepth(const glm::vec3& point)
	{
		return glm::dot(point - sharedGpuData.cameraPosition, cameraForward);
	}

	float GetPixelsPerWorldUnit(const glm::vec3& point)
	{
		float pixelsPerUnit = cameraProjectionScaleY * 0.5f * (float) currentViewportSize.y;
		return cameraIsPerspective ? pixelsPerUnit / glm::max(GetCameraDepth(point), 1e-4f) : pixelsPerUnit;
	}

	void DrawSkybox(const glm::mat4& cameraView, const glm::mat4& cameraProjection)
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

	/* In framebuffer pixels with y going up like glViewport */
	void GetRenderTargetRect(const RenderTarget& renderTarget, glm::uvec2& topLeft, glm::uvec2& bottomRight)
	{
		topLeft = glm::uvec2(
			renderTarget.framebuffer.size->x * renderTarget.topLeftOrigin.x + renderTarget.topLeftOffset.x,
			renderTarget.framebuffer.size->y * renderTarget.topLeftOrigin.y + renderTarget.topLeftOffset.y);
		bottomRight = glm::uvec2(
			renderTarget.framebuffer.size->x * renderTarget.bottomRightOrigin.x + renderTarget.bottomRightOffset.x,
			renderTarget.framebuffer.size->y * renderTarget.bottomRightOrigin.y + renderTarget.bottomRightOffset.y);
	}

	uint64_t GetRenderTargetArea(const RenderTarget& renderTarget)
	{
		glm::uvec2 topLeft, bottomRight;
		GetRenderTargetRect(renderTarget, topLeft, bottomRight);
		return (uint64_t) (bottomRight.x - topLeft.x) * (bottomRight.y - topLeft.y);
	}

	/* Writes 1 to the stencil where the render targets inside renderTargetId are,
	so the cameras drawing to renderTargetId leave them untouched */
	void MaskContainedRenderTargets(uint32_t renderTargetId)
	{
		gpu->stencilMode = NvrhiStencilMode::None;
		if (!gpu->surface->depth)
			return;
		const RenderTarget& renderTarget = renderTargets[renderTargetId];
		glm::uvec2 topLeft, bottomRight;
		GetRenderTargetRect(renderTarget, topLeft, bottomRight);

		bool anyMasked = false;
		for (uint32_t i = 0; i < renderTargets.size(); i++)
		{
			if (i == renderTargetId || renderTargets[i].framebuffer.id[0] != renderTarget.framebuffer.id[0])
				continue;
			glm::uvec2 innerTopLeft, innerBottomRight;
			GetRenderTargetRect(renderTargets[i], innerTopLeft, innerBottomRight);
			bool contained = glm::all(glm::greaterThanEqual(innerTopLeft, topLeft)) && glm::all(glm::lessThanEqual(innerBottomRight, bottomRight));
			bool sameRect = innerTopLeft == topLeft && innerBottomRight == bottomRight;
			bool empty = glm::any(glm::equal(innerTopLeft, innerBottomRight));
			if (!contained || sameRect || empty)
				continue;

			if (!anyMasked)
				Nvrhi::GetCommandList()->clearDepthStencilTexture(gpu->surface->depth, nvrhi::AllSubresources, false, 1.0f, true, 0);
			anyMasked = true;
			/* The clear quad covers the whole render target, WriteMask turns off its color and depth writes */
			BindRenderTarget(i);
			gpu->stencilMode = NvrhiStencilMode::WriteMask;
			DrawClearQuad(glm::vec4(0.0f), false);
		}
		if (!anyMasked)
			return;
		BindRenderTarget(renderTargetId);
		gpu->stencilMode = NvrhiStencilMode::SkipMasked;
	}

	nvrhi::IBindingSet* GetSkeletonBindingSet(const SkeletonData* skeletonData)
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
		return skeletonGpuData.rendererBindingSet;
	}

	void DrawPiece(NvrhiMaterial* material, nvrhi::IBindingSet* rendererBindingSet, const MeshGpuData& meshGpuData,
		uint32_t drawStart, uint32_t drawEnd, const std::unordered_map<std::string, UniformData>* uniformOverrides,
		uint32_t instanceCount = 1, bool depthWrite = true, nvrhi::IBuffer* particleBuffer = nullptr,
		nvrhi::ComparisonFunc depthFunc = nvrhi::ComparisonFunc::Less)
	{
		nvrhi::GraphicsState state;
		state.pipeline = material->GetPipeline(gpu->surface->framebuffer->getFramebufferInfo(), gpu->rendererLayout,
			nvrhi::PrimitiveType::TriangleList, true, depthWrite, depthFunc, gpu->stencilMode);
		if (state.pipeline == nullptr)
			return;
		state.framebuffer = gpu->surface->framebuffer;
		state.viewport.addViewportAndScissorRect(gpu->viewport);
		state.bindings.push_back(rendererBindingSet);
		material->Bind(state.bindings, GetMaterialResources(), uniformOverrides, particleBuffer);
		state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(meshGpuData.vertexBuffer).setSlot(0).setOffset(0) };
		state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(meshGpuData.indexBuffer).setFormat(nvrhi::Format::R32_UINT).setOffset(0);

		nvrhi::ICommandList* commandList = Nvrhi::GetCommandList();
		UploadSharedGpuData();
		commandList->setGraphicsState(state);
		commandList->drawIndexed(nvrhi::DrawArguments().setVertexCount(drawEnd - drawStart).setStartIndexLocation(drawStart).setInstanceCount(instanceCount));
	}

	/* Sets the camera part of SharedGpuData and the billboard vectors for the current viewport */
	void SetCameraMatrices(const Camera& camera, const Transform& cameraTransform, glm::mat4& outView, glm::mat4& outProjection)
	{
		float aspectRatio = (float) currentViewportSize.x / (float) currentViewportSize.y;
		if (camera.perspective)
		{
			if (aspectRatio == aspectRatio) // only if aspectRatio is not nan, it is nan when fullscreen and not visible
				outProjection = glm::perspective(
					camera.fieldOfView,
					aspectRatio,
					camera.nearClippingPlane,
					camera.farClippingPlane);
		}
		else
		{
			if (aspectRatio >= 1.0)
				outProjection = glm::ortho(
					-aspectRatio / 2.0f * camera.orthographicScale,
					aspectRatio / 2.0f * camera.orthographicScale,
					-0.5f * camera.orthographicScale,
					0.5f * camera.orthographicScale,
					camera.nearClippingPlane,
					camera.farClippingPlane);
			else
				outProjection = glm::ortho(
					-0.5f * camera.orthographicScale,
					0.5f * camera.orthographicScale,
					-1.0f / aspectRatio / 2.0f * camera.orthographicScale,
					1.0f / aspectRatio / 2.0f * camera.orthographicScale,
					camera.nearClippingPlane,
					camera.farClippingPlane);
		}

		outView = (glm::mat4)glm::conjugate(cameraTransform.rotation);
		outView = glm::translate(outView, -cameraTransform.position);

		sharedGpuData.cameraMatrix = clipSpaceDepthCorrection * outProjection * outView;
		sharedGpuData.cameraPosition = cameraTransform.position;

		cameraRight = cameraTransform.Right();
		cameraUp = cameraTransform.Up();
		cameraForward = cameraTransform.Forward();
		cameraProjectionScaleY = outProjection[1][1];
		cameraIsPerspective = camera.perspective;
	}

	/* Bake targets are surfaces, their id is the surface id */
	std::unordered_map<uint32_t, glm::uvec2> bakeTargetSizes;
	bool bakeOpenedOffscreenWork = false;

	Nvrhi::Surface* GetBakeSurface(uint32_t bakeTargetId)
	{
		std::unordered_map<uint32_t, glm::uvec2>::iterator it = bakeTargetSizes.find(bakeTargetId);
		assert(it != bakeTargetSizes.end());
		return Nvrhi::GetSurface(bakeTargetId, it->second);
	}

	/* Impostor LODs draw a camera facing quad. Each LOD group's impostor is baked the first time one of them is drawn, from
	the mesh being drawn so it has its materials, and the material drawing it has uniforms pointing into the entry */
	struct ImpostorDrawData
	{
		Impostor impostor;
		Material material;
		glm::vec3 boundingSphereCenter;
	};
	std::unordered_map<const LODGroup*, ImpostorDrawData> impostorDrawData;

	Material& GetImpostorMaterial(const Mesh& mesh)
	{
		std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator it = impostorDrawData.find(mesh.lodGroup);
		if (it != impostorDrawData.end())
			return it->second.material;
		ImpostorDrawData& drawData = impostorDrawData[mesh.lodGroup];
		printf("[Renderer] Baking impostor for LOD group %p\n", mesh.lodGroup);
		drawData.impostor.Bake(mesh);
		/* The bake framed the source mesh's bounding sphere */
		const Sphere& boundingSphere = mesh.GetBoundingSphere();
		drawData.boundingSphereCenter = boundingSphere.center;
		drawData.impostor.SetUpMaterial(drawData.material, &drawData.boundingSphereCenter, boundingSphere.radius);
		return drawData.material;
	}

	void DrawImpostor(const Mesh& mesh, const Transform& transform)
	{
		const MeshData& quad = Defaults::MeshDataPlane();
		NvrhiMaterial* material = GetOrCreateMaterial(&GetImpostorMaterial(mesh), quad.vertexBufferLayout);
		if (material == nullptr)
			return;
		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		DrawPiece(material, gpu->rendererBindingSet, GetOrCreateMeshGpuData(&quad), 0, quad.indexCount, nullptr);
	}


	void DrawDebugLines()
	{
		const std::vector<Debug::LineVertex>& lines = Debug::GetLines();
		if (lines.size() == 0)
			return;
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
}

std::vector<sf::Renderer::RenderTarget>& sf::Renderer::GetRenderTargets()
{
	return renderTargets;
}

bool sf::Renderer::Initialize(const Window& window, const Game::InitData& gameInitData)
{
	renderTargets.clear();
	RenderTarget windowRenderTarget;
	windowRenderTarget.framebuffer = window.GetFramebufferToDraw();
	windowRenderTarget.topLeftOrigin = glm::vec2(0.0f, 0.0f);
	windowRenderTarget.topLeftOffset = glm::ivec2(0u, 0u);
	windowRenderTarget.bottomRightOrigin = glm::vec2(1.0f, 1.0f);
	windowRenderTarget.bottomRightOffset = glm::ivec2(0u, 0u);
	windowRenderTarget.clearColor = gameInitData.clearColor;
	renderTargets.push_back(windowRenderTarget);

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

void sf::Renderer::BindRenderTarget(uint32_t renderTargetId)
{
	assert(renderTargetId < renderTargets.size());
	RenderTarget& renderTarget = renderTargets[renderTargetId];
	glm::uvec2 viewportTopLeft, viewportBottomRight;
	GetRenderTargetRect(renderTarget, viewportTopLeft, viewportBottomRight);
	currentViewportSize = glm::uvec2(viewportBottomRight.x - viewportTopLeft.x, viewportBottomRight.y - viewportTopLeft.y);
	sharedGpuData.renderTargetSize = glm::vec2((float) currentViewportSize.x, (float) currentViewportSize.y);
	/* glViewport measures y from the bottom, NVRHI from the top */
	float framebufferHeight = (float) renderTarget.framebuffer.size->y;
	gpu->viewport = nvrhi::Viewport(
		(float) viewportTopLeft.x, (float) viewportBottomRight.x,
		framebufferHeight - (float) viewportBottomRight.y, framebufferHeight - (float) viewportTopLeft.y,
		0.0f, 1.0f);
	boundRenderTargetId = renderTargetId;
}

void sf::Renderer::Clear(bool clearDepth)
{
	if (gpu->surface == nullptr)
		return;
	RenderTarget& renderTarget = renderTargets[boundRenderTargetId];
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

void sf::Renderer::BindCamera(const Camera& camera, const Transform& cameraTransform)
{
	float aspectRatio = (float) currentViewportSize.x / (float) currentViewportSize.y;

	FrustumCulling::ComputePlaneNormals(aspectRatio, camera, cameraTransform);

	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);

	DrawSkybox(cameraView, cameraProjection);
}

sf::Renderer::Stats sf::Renderer::FrameEnd()
{
	Debug::FrameEnd();
	Stats toReturn = stats;
	stats = Stats();
	return toReturn;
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

void sf::Renderer::DrawBakeMesh(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize,
	const Camera& camera, const Transform& cameraTransform, const Mesh& mesh, const Transform& meshTransform,
	const Material* materialOverride, bool matchDepth)
{
	const MeshData* meshData = mesh.GetSourceMeshData();
	assert(meshData != nullptr && meshData->vertexCountPerPrimitive == 3);

	/* Draws like a render target of the bake surface, the frame's state is put back after */
	Nvrhi::Surface* previousSurface = gpu->surface;
	nvrhi::Viewport previousViewport = gpu->viewport;
	NvrhiStencilMode previousStencilMode = gpu->stencilMode;
	glm::uvec2 previousViewportSize = currentViewportSize;
	SharedGpuData previousSharedGpuData = sharedGpuData;
	glm::vec3 previousCameraRight = cameraRight, previousCameraUp = cameraUp, previousCameraForward = cameraForward;
	float previousCameraProjectionScaleY = cameraProjectionScaleY;
	bool previousCameraIsPerspective = cameraIsPerspective;

	gpu->surface = GetBakeSurface(bakeTargetId);
	gpu->stencilMode = NvrhiStencilMode::None;
	gpu->viewport = nvrhi::Viewport(
		(float) viewportOffset.x, (float) (viewportOffset.x + viewportSize.x),
		(float) viewportOffset.y, (float) (viewportOffset.y + viewportSize.y),
		0.0f, 1.0f);
	currentViewportSize = viewportSize;
	sharedGpuData.renderTargetSize = glm::vec2((float) viewportSize.x, (float) viewportSize.y);
	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);
	sharedGpuData.modelMatrix = meshTransform.ComputeMatrix();

	MeshGpuData& meshGpuData = GetOrCreateMeshGpuData(meshData);
	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		const Material* material = materialOverride != nullptr ? materialOverride : mesh.materials[i];
		NvrhiMaterial* materialToUse = GetOrCreateMaterial(material, meshData->vertexBufferLayout);
		if (materialToUse == nullptr)
			continue;
		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);
		DrawPiece(materialToUse, gpu->rendererBindingSet, meshGpuData, drawStart, drawEnd,
			materialOverride != nullptr ? nullptr : &mesh.uniformOverrides[i], 1, !matchDepth, nullptr,
			matchDepth ? nvrhi::ComparisonFunc::Equal : nvrhi::ComparisonFunc::Less);
	}

	gpu->surface = previousSurface;
	gpu->viewport = previousViewport;
	gpu->stencilMode = previousStencilMode;
	currentViewportSize = previousViewportSize;
	sharedGpuData = previousSharedGpuData;
	cameraRight = previousCameraRight;
	cameraUp = previousCameraUp;
	cameraForward = previousCameraForward;
	cameraProjectionScaleY = previousCameraProjectionScaleY;
	cameraIsPerspective = previousCameraIsPerspective;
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

void sf::Renderer::DrawMeshShading(const Mesh& mesh, const Transform& transform)
{
	assert(mesh.materials.size() == 1);
	assert(mesh.materials[0]->UsesMeshShader());
	if (!Nvrhi::GetDevice()->queryFeatureSupport(nvrhi::Feature::Meshlets))
	{
		ReportUnsupported("Mesh shading without VK_EXT_mesh_shader");
		return;
	}
	NvrhiMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[0], 0u);
	if (materialToUse == nullptr)
		return;
	sharedGpuData.modelMatrix = transform.ComputeMatrix();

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
	commandList->dispatchMesh(mesh.materials[0]->meshWorkGroupCount);
}

void sf::Renderer::DrawMesh(const Mesh& mesh, const Transform& transform)
{
	const MeshData* sourceMeshData = mesh.GetSourceMeshData();
	if (sourceMeshData == nullptr)
	{
		DrawMeshShading(mesh, transform);
		return;
	}

	const Sphere boundingSphere = mesh.GetBoundingSphere().ApplyTransform(transform);
	if (!FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition))
		return;
	bool withinDrawDistance = Debug::IsSphereCloserThan(boundingSphere, sharedGpuData.cameraPosition, debugConfig.drawDistance);
	if (debugConfig.meshBoundingSpheres && withinDrawDistance)
		Debug::AddMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData = mesh.GetMeshData(meshCamDis2);
	/* Impostor LODs have no mesh data */
	if (meshData == nullptr)
	{
		if (debugConfig.impostors && withinDrawDistance)
			Debug::AddImpostorQuad(boundingSphere, sharedGpuData.cameraPosition);
		DrawImpostor(mesh, transform);
		return;
	}
	if (meshData->vertexCount == 0)
		return;
	if (meshData->vertexCountPerPrimitive == 3)
		stats.meshTriangles += meshData->indexCount / 3;
	else
	{
		assert(meshData->vertexCountPerPrimitive == 4);
		stats.meshQuads += meshData->indexCount / 4;
	}
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) == nullptr);
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) == nullptr);

	MeshGpuData& meshGpuData = GetOrCreateMeshGpuData(meshData);
	sharedGpuData.modelMatrix = transform.ComputeMatrix();

	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		NvrhiMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[i], meshData->vertexBufferLayout);
		if (materialToUse == nullptr)
			continue;
		if (mesh.materials[i]->UsesTessellation())
			assert(meshData->vertexCountPerPrimitive == mesh.materials[i]->tessPatchVertexCount);
		else
			assert(meshData->vertexCountPerPrimitive == 3);

		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);
		DrawPiece(materialToUse, gpu->rendererBindingSet, meshGpuData, drawStart, drawEnd, &mesh.uniformOverrides[i]);
	}
}

void sf::Renderer::DrawSkinnedMesh(const SkinnedMesh& mesh, const Transform& transform)
{
	const MeshData* sourceMeshData = mesh.GetSourceMeshData();
	assert(sourceMeshData != nullptr && mesh.skeletonData != nullptr);

	const Sphere boundingSphere = mesh.GetBoundingSphere().ApplyTransform(transform);
	if (!FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition))
		return;
	bool withinDrawDistance = Debug::IsSphereCloserThan(boundingSphere, sharedGpuData.cameraPosition, debugConfig.drawDistance);
	if (debugConfig.skinnedMeshBoundingSpheres && withinDrawDistance)
		Debug::AddSkinnedMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData = mesh.GetMeshData(meshCamDis2);
	/* Impostor LODs have no mesh data, and impostors can't show the animation */
	if (meshData == nullptr || meshData->vertexCount == 0)
		return;
	assert(meshData->vertexCountPerPrimitive == 3);
	stats.skinnedMeshTriangles += meshData->indexCount / 3;
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr);

	MeshGpuData& meshGpuData = GetOrCreateMeshGpuData(meshData);
	nvrhi::IBindingSet* rendererBindingSet = GetSkeletonBindingSet(mesh.skeletonData);
	sharedGpuData.modelMatrix = transform.ComputeMatrix();

	int32_t animate = mesh.skeletonData->animate ? 1 : 0;
	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		NvrhiMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[i], meshData->vertexBufferLayout);
		if (materialToUse == nullptr)
			continue;
		materialToUse->SetUniform("animate", &animate);

		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);
		DrawPiece(materialToUse, rendererBindingSet, meshGpuData, drawStart, drawEnd, &mesh.uniformOverrides[i]);
	}

	if (debugConfig.skeletons && withinDrawDistance)
		Debug::AddSkeleton(mesh, transform);
	if (debugConfig.skeletonsModelSpace && withinDrawDistance)
		Debug::AddSkeletonModelSpace(mesh, transform);
}

void sf::Renderer::DrawParticleSystem(const ParticleSystem& particleSystem, const Transform& transform, float deltaTime)
{
	const Buffer::Layout& particleBufferLayout = particleSystem.particleBufferLayout;
	NvrhiMaterial* materialToUse = GetOrCreateMaterial(particleSystem.material, particleSystem.meshData->vertexBufferLayout, particleBufferLayout);
	if (materialToUse == nullptr)
		return;
	MeshGpuData& meshGpuData = GetOrCreateMeshGpuData(particleSystem.meshData);

	if (!particleSystem.IsDynamic())
	{
		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		DrawPiece(materialToUse, gpu->rendererBindingSet, meshGpuData, 0, particleSystem.meshData->indexCount, nullptr, particleSystem.particleCount);
		return;
	}

	float cycleTotalTime = particleSystem.timeBetweenEmissions * (particleSystem.particleCount / particleSystem.particlesPerEmission);
	uint32_t particleSize = particleBufferLayout.GetSize();
	std::unordered_map<uint32_t, ParticleSystemData>::iterator it = gpu->particleSystems.find(particleSystem.id);
	if (it == gpu->particleSystems.end())
	{
		assert((particleSystem.particleCount % particleSystem.particlesPerEmission) == 0);
		ParticleSystemData newData;
		newData.particles.resize(particleSize * particleSystem.particleCount, 0);
		newData.buffer = Nvrhi::GetDevice()->createBuffer(nvrhi::BufferDesc()
			.setByteSize(newData.particles.size())
			.setStructStride(4)
			.setInitialState(nvrhi::ResourceStates::ShaderResource)
			.setKeepInitialState(true)
			.setDebugName("Particles"));
		Nvrhi::GetCommandList()->writeBuffer(newData.buffer, newData.particles.data(), newData.particles.size());
		it = gpu->particleSystems.emplace(particleSystem.id, std::move(newData)).first;
	}
	ParticleSystemData& data = it->second;
	data.material = particleSystem.material;
	data.meshData = particleSystem.meshData;
	assert(data.particles.size() == particleSize * particleSystem.particleCount);
	uint8_t* particles = data.particles.data();

	data.emitRequested |= particleSystem.emit;
	if (data.emissionTimer < 0.0f)
	{
		if (data.emitRequested)
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t emittingParticle = (data.currentParticle + i) % particleSystem.particleCount;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Position) != nullptr)
					*particleBufferLayout.Access<glm::vec3>(particles, Buffer::Component::Position, emittingParticle) = transform.position;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Rotation) != nullptr)
					*particleBufferLayout.Access<glm::quat>(particles, Buffer::Component::Rotation, emittingParticle) = transform.rotation;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Scale) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::Scale, emittingParticle) = transform.scale;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::SpawnTime) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::SpawnTime, emittingParticle) = data.cycleCurrentTime;

				if (particleSystem.onEmit != nullptr)
					particleSystem.onEmit(particleBufferLayout.Access(particles, emittingParticle));
			}
		}
		else
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t disablingParticle = (data.currentParticle + i) % particleSystem.particleCount;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Scale) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::Scale, disablingParticle) = 0.0f;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::SpawnTime) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::SpawnTime, disablingParticle) = -1.0f;
			}
		}

		/* particleCount is a multiple of particlesPerEmission, so an emission never wraps around the buffer */
		Nvrhi::GetCommandList()->writeBuffer(data.buffer,
			particleBufferLayout.Access(particles, data.currentParticle),
			particleSize * particleSystem.particlesPerEmission,
			particleSize * data.currentParticle);

		data.emissionTimer += particleSystem.timeBetweenEmissions;
		if (data.emitRequested)
			data.particlesToWaitFor = particleSystem.particleCount;
		else if (data.particlesToWaitFor > 0u)
			data.particlesToWaitFor -= particleSystem.particlesPerEmission;
		data.currentParticle = (data.currentParticle + particleSystem.particlesPerEmission) % particleSystem.particleCount;
		data.emitRequested = false;
	}

	if (data.particlesToWaitFor != 0)
	{
		materialToUse->SetUniform("PARTICLE_CYCLE_TIME", &data.cycleCurrentTime);
		materialToUse->SetUniform("PARTICLE_LIFETIME", &cycleTotalTime);
		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		/* Particles are depth tested but do not write depth */
		DrawPiece(materialToUse, gpu->rendererBindingSet, meshGpuData, 0, particleSystem.meshData->indexCount, nullptr, particleSystem.particleCount, false, data.buffer);
	}

	data.emissionTimer -= deltaTime;
	data.cycleCurrentTime = glm::mod(data.cycleCurrentTime + deltaTime, cycleTotalTime);
}

void sf::Renderer::DrawBitmapImage(const BitmapImage& bitmapImage, const ScreenCoordinates& screenCoordinates)
{
	if (gpu->spriteMaterial.material.vertShaderFilePath.empty())
	{
		gpu->spriteMaterial.material.vertShaderFilePath = "assets/shaders/sprite.vert";
		gpu->spriteMaterial.material.fragShaderFilePath = "assets/shaders/sprite.frag";
		gpu->spriteMaterial.material.isDoubleSided = true;
		gpu->spriteMaterial.material.uniforms["bitmap"].dataType = DataType::bitmap;
		gpu->spriteMaterial.material.uniforms["bitmap"].data.p = nullptr;
	}
	NvrhiMaterial* material = GetInternalMaterial(gpu->spriteMaterial, positionUvVertexLayout);
	if (material == nullptr)
		return;

	uint32_t vertexSize = positionUvVertexLayout.GetSize();
	CreateSpriteBuffers();

	glm::vec2 spriteTopLeft = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	if (bitmapImage.alignmentH != ALIGNMENT_LEFT) spriteTopLeft.x -= ((float)bitmapImage.bitmap->width) * (bitmapImage.alignmentH * 0.5f);
	if (bitmapImage.alignmentV != ALIGNMENT_LEFT) spriteTopLeft.y -= ((float)bitmapImage.bitmap->height) * (bitmapImage.alignmentV * 0.5f);
	spriteTopLeft = glm::vec2(glm::round(spriteTopLeft.x), glm::round(spriteTopLeft.y));
	glm::vec2 spriteSize = glm::vec2((float) bitmapImage.bitmap->width, (float) bitmapImage.bitmap->height);

	/* Same quad as the OpenGL backend, bitmaps are stored bottom row first */
	const glm::vec2 corners[4] = { { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f } };
	const glm::vec2 uvs[4] = { { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f } };
	std::vector<uint8_t> vertices(4 * vertexSize);
	for (uint32_t i = 0; i < 4; i++)
	{
		*positionUvVertexLayout.Access<glm::vec3>(vertices.data(), Buffer::Component::Position, i) = glm::vec3(spriteTopLeft + corners[i] * spriteSize, 0.0f);
		*positionUvVertexLayout.Access<glm::vec2>(vertices.data(), Buffer::Component::UV, i) = uvs[i];
	}
	Nvrhi::GetCommandList()->writeBuffer(gpu->spriteVertexBuffer, vertices.data(), vertices.size());

	std::unordered_map<std::string, UniformData> uniformOverrides;
	uniformOverrides["bitmap"].p = bitmapImage.bitmap;
	DrawInternal(material, gpu->spriteVertexBuffer, gpu->spriteIndexBuffer, 6, nvrhi::PrimitiveType::TriangleList,
		GetMaterialResources(gpu->clampSampler), &uniformOverrides);
}

void sf::Renderer::DrawBitmapBillboard(const BitmapBillboard& bitmapBillboard, const Transform& transform)
{
	if (bitmapBillboard.bitmap == nullptr || bitmapBillboard.bitmap->width == 0 || bitmapBillboard.bitmap->height == 0)
		return;
	if (!IsBillboardVisible(transform.position, bitmapBillboard.size))
		return;
	if (gpu->billboardMaterial.material.vertShaderFilePath.empty())
	{
		gpu->billboardMaterial.material.vertShaderFilePath = "assets/shaders/billboard.vert";
		gpu->billboardMaterial.material.fragShaderFilePath = "assets/shaders/sprite.frag";
		gpu->billboardMaterial.material.isDoubleSided = true;
		gpu->billboardMaterial.material.uniforms["bitmap"].dataType = DataType::bitmap;
		gpu->billboardMaterial.material.uniforms["bitmap"].data.p = nullptr;
	}
	NvrhiMaterial* material = GetInternalMaterial(gpu->billboardMaterial, positionUvVertexLayout);
	if (material == nullptr)
		return;
	CreateSpriteBuffers();

	glm::vec2 bitmapSize((float) bitmapBillboard.bitmap->width, (float) bitmapBillboard.bitmap->height);
	/* Half of the quad's width and height so its 4 corners are at size from the center */
	glm::vec2 billboardHalfSize = bitmapSize * (bitmapBillboard.size / glm::length(bitmapSize));
	glm::vec3 right = cameraRight * billboardHalfSize.x;
	glm::vec3 up = cameraUp * billboardHalfSize.y;
	/* Bitmaps are stored bottom row first, so v goes up like the camera's up axis */
	const glm::vec2 corners[4] = { { -1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f } };
	uint32_t vertexSize = positionUvVertexLayout.GetSize();
	std::vector<uint8_t> vertices(4 * vertexSize);
	for (uint32_t i = 0; i < 4; i++)
	{
		*positionUvVertexLayout.Access<glm::vec3>(vertices.data(), Buffer::Component::Position, i) = transform.position + right * corners[i].x + up * corners[i].y;
		*positionUvVertexLayout.Access<glm::vec2>(vertices.data(), Buffer::Component::UV, i) = corners[i] * 0.5f + 0.5f;
	}
	Nvrhi::GetCommandList()->writeBuffer(gpu->spriteVertexBuffer, vertices.data(), vertices.size());

	/* The bitmap gets mipmaps when it is uploaded, see CreateTextureFromBitmap */
	std::unordered_map<std::string, UniformData> uniformOverrides;
	uniformOverrides["bitmap"].p = bitmapBillboard.bitmap;
	DrawInternal(material, gpu->spriteVertexBuffer, gpu->spriteIndexBuffer, 6, nvrhi::PrimitiveType::TriangleList,
		GetMaterialResources(gpu->trilinearSampler), &uniformOverrides, false, true);
}

void sf::Renderer::DrawVectorBillboard(const VectorBillboard& vectorBillboard, const Transform& transform)
{
	if (vectorBillboard.vectorGraphic == nullptr)
		return;
	const glm::vec2& graphicSize = vectorBillboard.vectorGraphic->size;
	if (graphicSize.x <= 0.0f || graphicSize.y <= 0.0f)
		return;
	if (!IsBillboardVisible(transform.position, vectorBillboard.size))
		return;

	/* Half of the quad's width and height so its 4 corners are at size from the center */
	glm::vec2 billboardHalfSize = graphicSize * (vectorBillboard.size / glm::length(graphicSize));
	float worldUnitsPerGraphicUnit = billboardHalfSize.x * 2.0f / graphicSize.x;
	/* VectorGraphic coordinates start at the top left with y going down */
	glm::vec3 right = cameraRight * worldUnitsPerGraphicUnit;
	glm::vec3 down = -cameraUp * worldUnitsPerGraphicUnit;
	glm::vec3 topLeft = transform.position - cameraRight * billboardHalfSize.x + cameraUp * billboardHalfSize.y;
	float pixelsPerGraphicUnit = worldUnitsPerGraphicUnit * GetPixelsPerWorldUnit(transform.position);
	Nvrhi::DrawVectorGraphicInWorld(*vectorBillboard.vectorGraphic, topLeft, right, down, pixelsPerGraphicUnit, sharedGpuData.cameraMatrix,
		gpu->stencilMode, { gpu->surface->framebuffer, gpu->viewport, glm::vec2(currentViewportSize.x, currentViewportSize.y) });
}

void sf::Renderer::DrawVectorImage(const VectorImage& vectorImage, const ScreenCoordinates& screenCoordinates)
{
	if (vectorImage.vectorGraphic == nullptr)
		return;
	glm::vec2 imageSize = vectorImage.vectorGraphic->size * vectorImage.scale;
	glm::vec2 imageTopLeft = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	if (vectorImage.alignmentH != ALIGNMENT_LEFT) imageTopLeft.x -= imageSize.x * (vectorImage.alignmentH * 0.5f);
	if (vectorImage.alignmentV != ALIGNMENT_LEFT) imageTopLeft.y -= imageSize.y * (vectorImage.alignmentV * 0.5f);
	imageTopLeft = glm::vec2(glm::round(imageTopLeft.x), glm::round(imageTopLeft.y));
	Nvrhi::DrawVectorGraphic(*vectorImage.vectorGraphic, imageTopLeft, vectorImage.scale,
		{ gpu->surface->framebuffer, gpu->viewport, glm::vec2(currentViewportSize.x, currentViewportSize.y) });
}

void sf::Renderer::DrawText(const Text& text, const ScreenCoordinates& screenCoordinates)
{
	glm::vec2 anchor = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	Nvrhi::DrawVectorText(text, anchor, { gpu->surface->framebuffer, gpu->viewport, glm::vec2(currentViewportSize.x, currentViewportSize.y) });
}

sf::Renderer::Debug::Config& sf::Renderer::AccessDebugConfig()
{
	return debugConfig;
}

void sf::Renderer::DrawFramebuffer(const Framebuffer& framebuffer, float deltaTime)
{
	if (!Nvrhi::IsFrameActive())
		return;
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
			for (std::pair<const Material* const, std::unordered_map<uint32_t, NvrhiMaterial*>>& pair : gpu->materials)
				for (std::pair<const uint32_t, NvrhiMaterial*>& p : pair.second)
					if (p.second != nullptr)
						p.second->ClearBindingSets();
			if (gpu->skyboxMaterial.gpuMaterial != nullptr)
				gpu->skyboxMaterial.gpuMaterial->ClearBindingSets();
		}
		pendingEnvironment.Destroy();
	}
	gpu->surface = Nvrhi::GetSurface(*framebuffer.id, *framebuffer.size);
	if (gpu->surface == nullptr)
		return;

	/* Clear every render target using this framebuffer, bigger ones first so they do not clear the ones inside them */
	std::vector<uint32_t> clearOrder;
	for (uint32_t i = 0; i < renderTargets.size(); i++)
		if (renderTargets[i].framebuffer.id[0] == framebuffer.id[0])
			clearOrder.push_back(i);
	std::stable_sort(clearOrder.begin(), clearOrder.end(), [](uint32_t a, uint32_t b) {
		return GetRenderTargetArea(renderTargets[a]) > GetRenderTargetArea(renderTargets[b]); });
	for (uint32_t i : clearOrder)
	{
		BindRenderTarget(i);
		Clear(framebuffer.hasDepth);
	}

	/* For every scene, find the cameras and ui that render to targets using this framebuffer */
	for (sf::Scene* scene : sf::Scene::GetScenes())
	{
		entt::view<entt::get_t<Base, Camera, Transform>> cameraView = scene->GetRegistry().view<Base, Camera, Transform>();
		for (entt::entity entity : cameraView)
		{
			Base& base_ = cameraView.get<Base>(entity);
			Camera& camera_ = cameraView.get<Camera>(entity);
			Transform& transform_ = cameraView.get<Transform>(entity);
			if (camera_.renderTargetId == ~0)
				continue;
			if (renderTargets[camera_.renderTargetId].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(camera_.renderTargetId);
			MaskContainedRenderTargets(camera_.renderTargetId);
			BindCamera(camera_, transform_);

			entt::view<entt::get_t<Base, Mesh, Transform>> meshRenderView = scene->GetRegistry().view<Base, Mesh, Transform>();
			for (entt::entity entity : meshRenderView)
			{
				Base& base = meshRenderView.get<Base>(entity);
				Mesh& mesh = meshRenderView.get<Mesh>(entity);
				Transform& transform = meshRenderView.get<Transform>(entity);
				if (base.isEntityEnabled)
					DrawMesh(mesh, transform);
			}
			entt::view<entt::get_t<Base, SkinnedMesh, Transform>> skinnedMeshRenderView = scene->GetRegistry().view<Base, SkinnedMesh, Transform>();
			for (entt::entity entity : skinnedMeshRenderView)
			{
				Base& base = skinnedMeshRenderView.get<Base>(entity);
				SkinnedMesh& mesh = skinnedMeshRenderView.get<SkinnedMesh>(entity);
				Transform& transform = skinnedMeshRenderView.get<Transform>(entity);
				if (base.isEntityEnabled)
					DrawSkinnedMesh(mesh, transform);
			}
			entt::view<entt::get_t<Base, ParticleSystem, Transform>> particlesRenderView = scene->GetRegistry().view<Base, ParticleSystem, Transform>();
			for (entt::entity entity : particlesRenderView)
			{
				Base& base = particlesRenderView.get<Base>(entity);
				ParticleSystem& particleSystem = particlesRenderView.get<ParticleSystem>(entity);
				Transform& transform = particlesRenderView.get<Transform>(entity);
				if (base.isEntityEnabled)
					DrawParticleSystem(particleSystem, transform, deltaTime);
			}

			/* Billboards are transparent and do not write depth, so they go after everything else from back to front */
			struct BillboardDraw
			{
				float depth;
				const BitmapBillboard* bitmapBillboard;
				const VectorBillboard* vectorBillboard;
				const Transform* transform;
			};
			std::vector<BillboardDraw> billboardDraws;
			entt::view<entt::get_t<Base, BitmapBillboard, Transform>> bitmapBillboardRenderView = scene->GetRegistry().view<Base, BitmapBillboard, Transform>();
			for (entt::entity entity : bitmapBillboardRenderView)
			{
				Base& base = bitmapBillboardRenderView.get<Base>(entity);
				Transform& transform = bitmapBillboardRenderView.get<Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), &bitmapBillboardRenderView.get<BitmapBillboard>(entity), nullptr, &transform });
			}
			entt::view<entt::get_t<Base, VectorBillboard, Transform>> vectorBillboardRenderView = scene->GetRegistry().view<Base, VectorBillboard, Transform>();
			for (entt::entity entity : vectorBillboardRenderView)
			{
				Base& base = vectorBillboardRenderView.get<Base>(entity);
				Transform& transform = vectorBillboardRenderView.get<Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), nullptr, &vectorBillboardRenderView.get<VectorBillboard>(entity), &transform });
			}
			std::sort(billboardDraws.begin(), billboardDraws.end(), [](const BillboardDraw& a, const BillboardDraw& b) { return a.depth > b.depth; });
			for (const BillboardDraw& billboardDraw : billboardDraws)
			{
				if (billboardDraw.bitmapBillboard != nullptr)
					DrawBitmapBillboard(*billboardDraw.bitmapBillboard, *billboardDraw.transform);
				else
					DrawVectorBillboard(*billboardDraw.vectorBillboard, *billboardDraw.transform);
			}

			if (debugConfig.colliders)
			{
				entt::view<entt::get_t<Base, Collider, Transform>> colliderRenderView = scene->GetRegistry().view<Base, Collider, Transform>();
				for (entt::entity entity : colliderRenderView)
				{
					Base& base = colliderRenderView.get<Base>(entity);
					Collider& collider = colliderRenderView.get<Collider>(entity);
					Transform& transform = colliderRenderView.get<Transform>(entity);
					if (base.isEntityEnabled && Debug::IsColliderCloserThan(collider, transform, sharedGpuData.cameraPosition, debugConfig.drawDistance))
						Debug::AddCollider(collider, transform);
				}
			}

			DrawDebugLines();
		}
		gpu->stencilMode = NvrhiStencilMode::None;

		for (uint32_t i = 0; i < renderTargets.size(); i++) // a bit brute force
		{
			if (renderTargets[i].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(i);

			entt::view<entt::get_t<Base, BitmapImage, ScreenCoordinates>> bitmapImageRenderView = scene->GetRegistry().view<Base, BitmapImage, ScreenCoordinates>();
			for (entt::entity entity : bitmapImageRenderView)
			{
				Base& base = bitmapImageRenderView.get<Base>(entity);
				BitmapImage& bitmapImage = bitmapImageRenderView.get<BitmapImage>(entity);
				ScreenCoordinates& screenCooordinates = bitmapImageRenderView.get<ScreenCoordinates>(entity);
				if (base.isEntityEnabled && bitmapImage.renderTargetId == i)
					DrawBitmapImage(bitmapImage, screenCooordinates);
			}
			entt::view<entt::get_t<Base, VectorImage, ScreenCoordinates>> vectorImageRenderView = scene->GetRegistry().view<Base, VectorImage, ScreenCoordinates>();
			for (entt::entity entity : vectorImageRenderView)
			{
				Base& base = vectorImageRenderView.get<Base>(entity);
				VectorImage& vectorImage = vectorImageRenderView.get<VectorImage>(entity);
				ScreenCoordinates& screenCooordinates = vectorImageRenderView.get<ScreenCoordinates>(entity);
				if (base.isEntityEnabled && vectorImage.renderTargetId == i)
					DrawVectorImage(vectorImage, screenCooordinates);
			}
			entt::view<entt::get_t<Base, Text, ScreenCoordinates>> textRenderView = scene->GetRegistry().view<Base, Text, ScreenCoordinates>();
			for (entt::entity entity : textRenderView)
			{
				Base& base = textRenderView.get<Base>(entity);
				Text& text = textRenderView.get<Text>(entity);
				ScreenCoordinates& screenCooordinates = textRenderView.get<ScreenCoordinates>(entity);
				if (base.isEntityEnabled && text.renderTargetId == i)
					DrawText(text, screenCooordinates);
			}
		}
	}

	Nvrhi::ResolveSurface(*framebuffer.id);
	gpu->surface = nullptr;
}

void sf::Renderer::InvalidateMeshData(const MeshData& meshData)
{
	EraseParticleSystems(nullptr, &meshData);
	if (gpu->meshes.erase(&meshData) > 0)
		printf("[Renderer] Invalidated GPU mesh for %p\n", &meshData);
}

void sf::Renderer::InvalidateSkeletonData(const SkeletonData& skeletonData)
{
	if (gpu->skeletons.erase(&skeletonData) > 0)
		printf("[Renderer] Invalidated GPU skeleton for %p\n", &skeletonData);
}

void sf::Renderer::InvalidateLODGroup(const LODGroup& lodGroup)
{
	std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator impostorIt = impostorDrawData.find(&lodGroup);
	if (impostorIt != impostorDrawData.end())
	{
		InvalidateMaterial(impostorIt->second.material);
		impostorIt->second.impostor.Destroy();
		impostorDrawData.erase(impostorIt);
		printf("[Renderer] Invalidated impostor for LOD group %p\n", &lodGroup);
	}
	uint32_t count = 0;
	for (const LOD& lod : lodGroup.lods)
	{
		/* Only custom meshes belong to the group */
		if (lod.type != LODType::CustomMesh)
			continue;
		EraseParticleSystems(nullptr, lod.customMesh);
		if (gpu->meshes.erase(lod.customMesh) == 0)
			continue;
		printf("[Renderer] Invalidated GPU mesh for %p\n", lod.customMesh);
		count++;
	}
	printf("[Renderer] Invalidated %u GPU meshes for LOD group %p\n", count, &lodGroup);
}

void sf::Renderer::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	Nvrhi::InvalidateVectorGraphic(vectorGraphic);
}

void sf::Renderer::InvalidateMaterial(const Material& material)
{
	EraseParticleSystems(&material, nullptr);
	std::unordered_map<const Material*, std::unordered_map<uint32_t, NvrhiMaterial*>>::iterator it = gpu->materials.find(&material);
	if (it == gpu->materials.end())
		return;
	for (std::pair<const uint32_t, NvrhiMaterial*>& p : it->second)
	{
		if (p.second == nullptr)
			continue;
		p.second->Delete();
		delete p.second;
	}
	gpu->materials.erase(it);
	printf("[Renderer] Invalidated GPU material for %p\n", &material);
}

void sf::Renderer::Terminate()
{
	if (gpu != nullptr)
	{
		Nvrhi::GetDevice()->waitForIdle();
		for (std::pair<const Material* const, std::unordered_map<uint32_t, NvrhiMaterial*>>& pair : gpu->materials)
		{
			for (std::pair<const uint32_t, NvrhiMaterial*>& p : pair.second)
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
	for (std::pair<const LODGroup* const, ImpostorDrawData>& pair : impostorDrawData)
		pair.second.impostor.Destroy();
	impostorDrawData.clear();
	pendingEnvironment.Destroy();
	Nvrhi::Terminate();
	Nvrhi::TerminateShaderCompiler();
}
