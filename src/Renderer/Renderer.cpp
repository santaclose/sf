#include <Renderer/Renderer.h>
#include <Renderer/Backend.h>
#include <Renderer/FrustumCulling.h>

#include <algorithm>
#include <assert.h>
#include <cstdio>
#include <unordered_map>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/norm.hpp>

#include <Components/Camera.h>
#include <Components/Collider.h>

#include <Defaults.h>
#include <Impostor.h>

namespace sf::Renderer
{
	Stats stats;
	Debug::Config debugConfig;

	glm::uvec2 currentViewportSize;
	std::vector<RenderTarget> renderTargets;
	uint32_t boundRenderTargetId = 0;

	SharedGpuData sharedGpuData;
	/* Billboards face the camera, set in BindCamera */
	glm::vec3 cameraRight, cameraUp, cameraForward;
	float cameraProjectionScaleY = 1.0f; // projection[1][1], pixels per world unit is this times half the viewport height, divided by the depth when perspective
	bool cameraIsPerspective = true;

	struct ParticleSystemData
	{
		float emissionTimer = 0.0f;
		float cycleCurrentTime = 0.0f;
		uint32_t currentParticle = 0;
		uint32_t particlesToWaitFor = 0;
		bool emitRequested = false; // emit can be true in frames between emissions
		std::vector<uint8_t> particles; // laid out as ParticleSystem::particleBufferLayout, the backend's particle buffer is a copy
		/* What the system last drew with, so invalidating either of them also drops this */
		const Material* material = nullptr;
		const MeshData* meshData = nullptr;
	};
	std::unordered_map<uint32_t, ParticleSystemData> particleSystemData; // by ParticleSystem::id

	/* Impostor LODs draw a camera facing quad. Each LOD group's impostor is baked once from its source mesh, the first time
	one of them is drawn, and the uniforms drawing it point into the entry. MeshData doesn't have materials so they come from
	the mesh being drawn, all the meshes with the same LOD group are expected to have the same ones */
	struct ImpostorDrawData
	{
		Impostor impostor;
		std::unordered_map<std::string, Uniform> uniforms;
		glm::vec3 boundingSphereCenter;
	};
	std::unordered_map<const LODGroup*, ImpostorDrawData> impostorDrawData;
	/* Draws the impostors that have everything baked, its shader doesn't define ImpostorDraw */
	Material bakedImpostorMaterial;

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

	glm::vec2 GetViewportSize()
	{
		return glm::vec2((float) currentViewportSize.x, (float) currentViewportSize.y);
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

	/* Sets the stencil to 1 where the render targets inside renderTargetId are and enables the stencil test,
	so the cameras drawing to renderTargetId leave them untouched */
	void MaskContainedRenderTargets(uint32_t renderTargetId)
	{
		Backend::SetStencilMode(StencilMode::None);
		const RenderTarget& renderTarget = renderTargets[renderTargetId];
		if (!Backend::CanMaskRenderTargets(renderTarget))
			return;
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
				Backend::ClearStencil();
			anyMasked = true;
			BindRenderTarget(i);
			Backend::WriteStencilMask();
		}
		if (!anyMasked)
			return;
		BindRenderTarget(renderTargetId);
		Backend::SetStencilMode(StencilMode::SkipMasked);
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

		sharedGpuData.cameraMatrix = Backend::GetClipSpaceCorrection() * outProjection * outView;
		sharedGpuData.cameraPosition = cameraTransform.position;

		cameraRight = cameraTransform.Right();
		cameraUp = cameraTransform.Up();
		cameraForward = cameraTransform.Forward();
		cameraProjectionScaleY = outProjection[1][1];
		cameraIsPerspective = camera.perspective;
	}

	/* Erases the particle systems that last drew with this material or mesh, either can be null */
	void EraseParticleSystems(const Material* material, const MeshData* meshData)
	{
		std::unordered_map<uint32_t, ParticleSystemData>::iterator it = particleSystemData.begin();
		while (it != particleSystemData.end())
		{
			bool usesMaterial = material != nullptr && it->second.material == material;
			bool usesMeshData = meshData != nullptr && it->second.meshData == meshData;
			if (!usesMaterial && !usesMeshData)
			{
				it++;
				continue;
			}
			Backend::DestroyParticleBuffer(it->first);
			it = particleSystemData.erase(it);
		}
	}

	ImpostorDrawData& GetImpostorDrawData(const Mesh& mesh)
	{
		std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator it = impostorDrawData.find(mesh.lodGroup);
		if (it != impostorDrawData.end())
			return it->second;
		ImpostorDrawData& drawData = impostorDrawData[mesh.lodGroup];
		printf("[Renderer] Baking impostor for LOD group %p\n", mesh.lodGroup);
		drawData.impostor.Bake(mesh);
		/* The bake framed the source mesh's bounding sphere */
		const Sphere& boundingSphere = mesh.GetBoundingSphere();
		drawData.boundingSphereCenter = boundingSphere.center;
		drawData.impostor.SetUpUniforms(drawData.uniforms, &drawData.boundingSphereCenter, boundingSphere.radius);
		return drawData;
	}

	void DrawImpostor(const Mesh& mesh, const Transform& transform)
	{
		const MeshData& quad = Defaults::MeshDataPlane();
		ImpostorDrawData& drawData = GetImpostorDrawData(mesh);
		PieceDraw draw;
		draw.shaderPart = ShaderPart::Impostor;
		draw.impostorUniforms = &drawData.uniforms;
		draw.meshData = &quad;
		draw.drawEnd = quad.indexCount;
		const Material* shadingMaterial = Impostor::GetShadingMaterial(mesh);
		if (shadingMaterial != nullptr)
		{
			draw.material = shadingMaterial;
			draw.uniformOverrides = &mesh.uniformOverrides[0];
		}
		else
		{
			bakedImpostorMaterial.vertShaderFilePath = "assets/shaders/impostor.vert";
			bakedImpostorMaterial.fragShaderFilePath = "assets/shaders/impostor.frag";
			draw.material = &bakedImpostorMaterial;
		}
		sharedGpuData.modelTransform = transform;
		Backend::DrawPiece(draw);
	}

	void DrawDebugLines()
	{
		const std::vector<Debug::LineVertex>& lines = Debug::GetLines();
		if (lines.size() == 0)
			return;
		Backend::DrawDebugLines(lines);
	}

	/* The 4 corners of a bitmap quad, bitmaps are stored bottom row first */
	void SetQuadVertices(uint8_t* vertices, const glm::vec3 positions[4])
	{
		const Buffer::Layout& layout = GetQuadVertexLayout();
		const glm::vec2 uvs[4] = { { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f } };
		for (uint32_t i = 0; i < 4; i++)
		{
			*layout.Access<glm::vec3>(vertices, Buffer::Component::Position, i) = positions[i];
			*layout.Access<glm::vec2>(vertices, Buffer::Component::UV, i) = uvs[i];
		}
	}
}

const sf::Renderer::SharedGpuData& sf::Renderer::GetSharedGpuData()
{
	return sharedGpuData;
}

const sf::Buffer::Layout& sf::Renderer::GetQuadVertexLayout()
{
	static const Buffer::Layout layout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::UV
	});
	return layout;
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

	return Backend::Initialize(window, gameInitData);
}

void sf::Renderer::BindRenderTarget(uint32_t renderTargetId)
{
	assert(renderTargetId < renderTargets.size());
	RenderTarget& renderTarget = renderTargets[renderTargetId];
	glm::uvec2 viewportTopLeft, viewportBottomRight;
	GetRenderTargetRect(renderTarget, viewportTopLeft, viewportBottomRight);
	currentViewportSize = glm::uvec2(viewportBottomRight.x - viewportTopLeft.x, viewportBottomRight.y - viewportTopLeft.y);
	sharedGpuData.renderTargetSize = GetViewportSize();
	Backend::SetViewport(renderTarget, viewportTopLeft, viewportBottomRight);
	boundRenderTargetId = renderTargetId;
}

void sf::Renderer::Clear(bool clearDepth)
{
	Backend::Clear(renderTargets[boundRenderTargetId], clearDepth);
}

void sf::Renderer::BindCamera(const Camera& camera, const Transform& cameraTransform)
{
	float aspectRatio = (float) currentViewportSize.x / (float) currentViewportSize.y;

	FrustumCulling::ComputePlaneNormals(aspectRatio, camera, cameraTransform);

	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);

	Backend::DrawSkybox(cameraView, cameraProjection);
}

sf::Renderer::Stats sf::Renderer::FrameEnd()
{
	Debug::FrameEnd();
	Stats toReturn = stats;
	stats = Stats();
	return toReturn;
}

void sf::Renderer::DrawBakeMesh(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize,
	const Camera& camera, const Transform& cameraTransform, const Mesh& mesh, const Transform& meshTransform,
	const Material* materialOverride, bool matchDepth, bool skipImpostorPart)
{
	const MeshData* meshData = mesh.GetSourceMeshData();
	assert(meshData != nullptr && meshData->vertexCountPerPrimitive == 3);

	/* Draws like a render target of the bake target, the frame's state is put back after */
	glm::uvec2 previousViewportSize = currentViewportSize;
	SharedGpuData previousSharedGpuData = sharedGpuData;
	glm::vec3 previousCameraRight = cameraRight, previousCameraUp = cameraUp, previousCameraForward = cameraForward;
	float previousCameraProjectionScaleY = cameraProjectionScaleY;
	bool previousCameraIsPerspective = cameraIsPerspective;

	Backend::BeginBakeDraw(bakeTargetId, viewportOffset, viewportSize);
	currentViewportSize = viewportSize;
	sharedGpuData.renderTargetSize = GetViewportSize();
	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);
	sharedGpuData.modelTransform = meshTransform;

	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		PieceDraw draw;
		draw.material = materialOverride != nullptr ? materialOverride : mesh.materials[i];
		draw.shaderPart = skipImpostorPart ? ShaderPart::Bake : ShaderPart::Full;
		draw.meshData = meshData;
		meshData->GetPieceLimits(i, draw.drawStart, draw.drawEnd);
		draw.uniformOverrides = materialOverride != nullptr ? nullptr : &mesh.uniformOverrides[i];
		draw.depthMode = matchDepth ? DepthMode::MatchExisting : DepthMode::Write;
		Backend::DrawPiece(draw);
	}

	Backend::EndBakeDraw();
	currentViewportSize = previousViewportSize;
	sharedGpuData = previousSharedGpuData;
	cameraRight = previousCameraRight;
	cameraUp = previousCameraUp;
	cameraForward = previousCameraForward;
	cameraProjectionScaleY = previousCameraProjectionScaleY;
	cameraIsPerspective = previousCameraIsPerspective;
}

void sf::Renderer::DrawMeshShading(const Mesh& mesh, const Transform& transform)
{
	assert(mesh.materials.size() == 1);
	assert(mesh.materials[0]->UsesMeshShader());
	sharedGpuData.modelTransform = transform;
	Backend::DrawMeshShading(mesh.materials[0]);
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
	uint32_t lod = mesh.GetCurrentLOD(meshCamDis2);
	switch (mesh.GetLODType(lod))
	{
	case LODType::Culled:
		return;
	case LODType::Impostor:
		if (debugConfig.impostors && withinDrawDistance)
			Debug::AddImpostorQuad(boundingSphere, sharedGpuData.cameraPosition);
		DrawImpostor(mesh, transform);
		return;
	default:
		break;
	}
	const MeshData* meshData = &mesh.GetMeshDataForLOD(lod);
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

	sharedGpuData.modelTransform = transform;
	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		if (mesh.materials[i]->UsesTessellation())
			assert(meshData->vertexCountPerPrimitive == mesh.materials[i]->tessPatchVertexCount);
		else
			assert(meshData->vertexCountPerPrimitive == 3);

		PieceDraw draw;
		draw.material = mesh.materials[i];
		draw.meshData = meshData;
		meshData->GetPieceLimits(i, draw.drawStart, draw.drawEnd);
		draw.uniformOverrides = &mesh.uniformOverrides[i];
		Backend::DrawPiece(draw);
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
	uint32_t lod = mesh.GetCurrentLOD(meshCamDis2);
	/* Impostors can't show the animation */
	LODType lodType = mesh.GetLODType(lod);
	if (lodType == LODType::Culled || lodType == LODType::Impostor)
		return;
	const MeshData* meshData = &mesh.GetMeshDataForLOD(lod);
	if (meshData->vertexCount == 0)
		return;
	assert(meshData->vertexCountPerPrimitive == 3);
	stats.skinnedMeshTriangles += meshData->indexCount / 3;
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr);

	Backend::UpdateSkinningBuffer(mesh.skeletonData);
	sharedGpuData.modelTransform = transform;
	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		PieceDraw draw;
		draw.material = mesh.materials[i];
		draw.meshData = meshData;
		meshData->GetPieceLimits(i, draw.drawStart, draw.drawEnd);
		draw.uniformOverrides = &mesh.uniformOverrides[i];
		draw.skeletonData = mesh.skeletonData;
		Backend::DrawPiece(draw);
	}

	if (debugConfig.skeletons && withinDrawDistance)
		Debug::AddSkeleton(mesh, transform);
	if (debugConfig.skeletonsModelSpace && withinDrawDistance)
		Debug::AddSkeletonModelSpace(mesh, transform);
}

void sf::Renderer::DrawParticleSystem(const ParticleSystem& particleSystem, const Transform& transform, float deltaTime)
{
	const Buffer::Layout& particleBufferLayout = particleSystem.particleBufferLayout;
	PieceDraw draw;
	draw.material = particleSystem.material;
	draw.meshData = particleSystem.meshData;
	draw.drawEnd = particleSystem.meshData->indexCount;
	draw.instanceCount = particleSystem.particleCount;
	draw.particleBufferLayout = particleBufferLayout;

	if (!particleSystem.IsDynamic())
	{
		sharedGpuData.modelTransform = transform;
		Backend::DrawPiece(draw);
		return;
	}

	float cycleTotalTime = particleSystem.timeBetweenEmissions * (particleSystem.particleCount / particleSystem.particlesPerEmission);
	uint32_t particleSize = particleBufferLayout.GetSize();
	std::unordered_map<uint32_t, ParticleSystemData>::iterator it = particleSystemData.find(particleSystem.id);
	if (it == particleSystemData.end())
	{
		assert((particleSystem.particleCount % particleSystem.particlesPerEmission) == 0);
		ParticleSystemData newData;
		newData.particles.resize(particleSize * particleSystem.particleCount, 0);
		Backend::CreateParticleBuffer(particleSystem.id, newData.particles.data(), (uint32_t) newData.particles.size());
		it = particleSystemData.emplace(particleSystem.id, std::move(newData)).first;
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
		Backend::UpdateParticleBuffer(particleSystem.id, (const uint8_t*) particleBufferLayout.Access(particles, data.currentParticle),
			particleSize * data.currentParticle, particleSize * particleSystem.particlesPerEmission);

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
		sharedGpuData.modelTransform = transform;
		draw.particleSystemId = particleSystem.id;
		draw.particleCycleTime = data.cycleCurrentTime;
		draw.particleLifetime = cycleTotalTime;
		/* Particles are depth tested but do not write depth */
		draw.depthMode = DepthMode::TestOnly;
		Backend::DrawPiece(draw);
	}

	data.emissionTimer -= deltaTime;
	data.cycleCurrentTime = glm::mod(data.cycleCurrentTime + deltaTime, cycleTotalTime);
}

void sf::Renderer::DrawBitmapImage(const BitmapImage& bitmapImage, const ScreenCoordinates& screenCoordinates)
{
	glm::vec2 spriteTopLeft = screenCoordinates.origin * GetViewportSize() + (glm::vec2) screenCoordinates.offset;
	if (bitmapImage.alignmentH != Alignment::Left) spriteTopLeft.x -= ((float)bitmapImage.bitmap->width) * ((float) bitmapImage.alignmentH * 0.5f);
	if (bitmapImage.alignmentV != Alignment::Top) spriteTopLeft.y -= ((float)bitmapImage.bitmap->height) * ((float) bitmapImage.alignmentV * 0.5f);
	spriteTopLeft = glm::vec2(glm::round(spriteTopLeft.x), glm::round(spriteTopLeft.y));
	glm::vec2 spriteSize = glm::vec2((float) bitmapImage.bitmap->width, (float) bitmapImage.bitmap->height);

	/* Screen y goes down, the bottom row of the bitmap goes to the bottom of the quad */
	const glm::vec2 corners[4] = { { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f } };
	glm::vec3 positions[4];
	for (uint32_t i = 0; i < 4; i++)
		positions[i] = glm::vec3(spriteTopLeft + corners[i] * spriteSize, 0.0f);
	std::vector<uint8_t> vertices(4 * GetQuadVertexLayout().GetSize());
	SetQuadVertices(vertices.data(), positions);
	Backend::DrawBitmapQuad(bitmapImage.bitmap, vertices.data(), false);
}

void sf::Renderer::DrawBitmapBillboard(const BitmapBillboard& bitmapBillboard, const Transform& transform)
{
	if (bitmapBillboard.bitmap == nullptr || bitmapBillboard.bitmap->width == 0 || bitmapBillboard.bitmap->height == 0)
		return;
	if (!IsBillboardVisible(transform.position, bitmapBillboard.size))
		return;

	glm::vec2 bitmapSize((float) bitmapBillboard.bitmap->width, (float) bitmapBillboard.bitmap->height);
	/* Half of the quad's width and height so its 4 corners are at size from the center */
	glm::vec2 billboardHalfSize = bitmapSize * (bitmapBillboard.size / glm::length(bitmapSize));
	glm::vec3 right = cameraRight * billboardHalfSize.x;
	glm::vec3 up = cameraUp * billboardHalfSize.y;
	/* v goes up like the camera's up axis */
	const glm::vec2 corners[4] = { { -1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f } };
	glm::vec3 positions[4];
	for (uint32_t i = 0; i < 4; i++)
		positions[i] = transform.position + right * corners[i].x + up * corners[i].y;
	std::vector<uint8_t> vertices(4 * GetQuadVertexLayout().GetSize());
	SetQuadVertices(vertices.data(), positions);
	Backend::DrawBitmapQuad(bitmapBillboard.bitmap, vertices.data(), true);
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
	Backend::DrawVectorGraphicInWorld(*vectorBillboard.vectorGraphic, topLeft, right, down, pixelsPerGraphicUnit, sharedGpuData.cameraMatrix, GetViewportSize());
}

void sf::Renderer::DrawVectorImage(const VectorImage& vectorImage, const ScreenCoordinates& screenCoordinates)
{
	if (vectorImage.vectorGraphic == nullptr)
		return;
	glm::vec2 imageSize = vectorImage.vectorGraphic->size * vectorImage.scale;
	glm::vec2 imageTopLeft = screenCoordinates.origin * GetViewportSize() + (glm::vec2) screenCoordinates.offset;
	if (vectorImage.alignmentH != Alignment::Left) imageTopLeft.x -= imageSize.x * ((float) vectorImage.alignmentH * 0.5f);
	if (vectorImage.alignmentV != Alignment::Top) imageTopLeft.y -= imageSize.y * ((float) vectorImage.alignmentV * 0.5f);
	imageTopLeft = glm::vec2(glm::round(imageTopLeft.x), glm::round(imageTopLeft.y));
	Backend::DrawVectorGraphic(*vectorImage.vectorGraphic, imageTopLeft, vectorImage.scale, GetViewportSize());
}

void sf::Renderer::DrawText(const Text& text, const ScreenCoordinates& screenCoordinates)
{
	glm::vec2 anchor = screenCoordinates.origin * GetViewportSize() + (glm::vec2) screenCoordinates.offset;
	Backend::DrawText(text, anchor, GetViewportSize());
}

sf::Renderer::Debug::Config& sf::Renderer::AccessDebugConfig()
{
	return debugConfig;
}

void sf::Renderer::DrawFramebuffer(const Framebuffer& framebuffer, float deltaTime)
{
	if (!Backend::BeginFramebuffer(framebuffer))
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
		auto cameraView = scene->GetRegistry().view<Base, Camera, Transform>();
		for (auto entity : cameraView)
		{
			auto [base_, camera_, transform_] = cameraView.get<Base, Camera, Transform>(entity);
			if (camera_.renderTargetId == ~0)
				continue;
			if (renderTargets[camera_.renderTargetId].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(camera_.renderTargetId);
			MaskContainedRenderTargets(camera_.renderTargetId);
			BindCamera(camera_, transform_);

			auto meshRenderView = scene->GetRegistry().view<Base, Mesh, Transform>();
			for (auto entity : meshRenderView)
			{
				auto [base, mesh, transform] = meshRenderView.get<Base, Mesh, Transform>(entity);
				if (base.isEntityEnabled)
					DrawMesh(mesh, transform);
			}
			auto skinnedMeshRenderView = scene->GetRegistry().view<Base, SkinnedMesh, Transform>();
			for (auto entity : skinnedMeshRenderView)
			{
				auto [base, mesh, transform] = skinnedMeshRenderView.get<Base, SkinnedMesh, Transform>(entity);
				if (base.isEntityEnabled)
					DrawSkinnedMesh(mesh, transform);
			}
			auto particlesRenderView = scene->GetRegistry().view<Base, ParticleSystem, Transform>();
			for (auto entity : particlesRenderView)
			{
				auto [base, particleSystem, transform] = particlesRenderView.get<Base, ParticleSystem, Transform>(entity);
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
			auto bitmapBillboardView = scene->GetRegistry().view<Base, BitmapBillboard, Transform>();
			for (auto entity : bitmapBillboardView)
			{
				auto [base, bitmapBillboard, transform] = bitmapBillboardView.get<Base, BitmapBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), &bitmapBillboard, nullptr, &transform });
			}
			auto vectorBillboardView = scene->GetRegistry().view<Base, VectorBillboard, Transform>();
			for (auto entity : vectorBillboardView)
			{
				auto [base, vectorBillboard, transform] = vectorBillboardView.get<Base, VectorBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), nullptr, &vectorBillboard, &transform });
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
				auto colliderView = scene->GetRegistry().view<Base, Collider, Transform>();
				for (auto entity : colliderView)
				{
					auto [base, collider, transform] = colliderView.get<Base, Collider, Transform>(entity);
					if (base.isEntityEnabled && Debug::IsColliderCloserThan(collider, transform, sharedGpuData.cameraPosition, debugConfig.drawDistance))
						Debug::AddCollider(collider, transform);
				}
			}

			DrawDebugLines();
		}

		Backend::SetStencilMode(StencilMode::None);
		Backend::BeginScreenSpace();

		for (uint32_t i = 0; i < renderTargets.size(); i++) // a bit brute force
		{
			if (renderTargets[i].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(i);

			auto bitmapImageRenderView = scene->GetRegistry().view<Base, BitmapImage, ScreenCoordinates>();
			for (auto entity : bitmapImageRenderView)
			{
				auto [base, bitmapImage, screenCooordinates] = bitmapImageRenderView.get<Base, BitmapImage, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && bitmapImage.renderTargetId == i)
					DrawBitmapImage(bitmapImage, screenCooordinates);
			}
			auto vectorImageRenderView = scene->GetRegistry().view<Base, VectorImage, ScreenCoordinates>();
			for (auto entity : vectorImageRenderView)
			{
				auto [base, vectorImage, screenCooordinates] = vectorImageRenderView.get<Base, VectorImage, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && vectorImage.renderTargetId == i)
					DrawVectorImage(vectorImage, screenCooordinates);
			}
			auto textRenderView = scene->GetRegistry().view<Base, Text, ScreenCoordinates>();
			for (auto entity : textRenderView)
			{
				auto [base, text, screenCooordinates] = textRenderView.get<Base, Text, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && text.renderTargetId == i)
					DrawText(text, screenCooordinates);
			}
		}
	}

	Backend::EndFramebuffer(framebuffer);
}

void sf::Renderer::InvalidateMeshData(const MeshData& meshData)
{
	EraseParticleSystems(nullptr, &meshData);
	if (Backend::InvalidateMeshData(meshData))
		printf("[Renderer] Invalidated GPU mesh for %p\n", &meshData);
}

void sf::Renderer::InvalidateSkeletonData(const SkeletonData& skeletonData)
{
	if (Backend::InvalidateSkeletonData(skeletonData))
		printf("[Renderer] Invalidated GPU skeleton for %p\n", &skeletonData);
}

void sf::Renderer::InvalidateLODGroup(const LODGroup& lodGroup)
{
	std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator impostorIt = impostorDrawData.find(&lodGroup);
	if (impostorIt != impostorDrawData.end())
	{
		Backend::InvalidateBitmap(impostorIt->second.impostor.albedoAtlas);
		Backend::InvalidateBitmap(impostorIt->second.impostor.normalDepthAtlas);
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
		if (!Backend::InvalidateMeshData(*lod.customMesh))
			continue;
		printf("[Renderer] Invalidated GPU mesh for %p\n", lod.customMesh);
		count++;
	}
	printf("[Renderer] Invalidated %u GPU meshes for LOD group %p\n", count, &lodGroup);
}

void sf::Renderer::InvalidateMaterial(const Material& material)
{
	EraseParticleSystems(&material, nullptr);
	if (Backend::InvalidateMaterial(material))
		printf("[Renderer] Invalidated GPU material for %p\n", &material);
}

void sf::Renderer::InvalidateBitmap(const Bitmap& bitmap)
{
	if (Backend::InvalidateBitmap(bitmap))
		printf("[Renderer] Invalidated GPU texture for %p\n", &bitmap);
}

void sf::Renderer::Terminate()
{
	Backend::Terminate();
	particleSystemData.clear();
	for (std::pair<const LODGroup* const, ImpostorDrawData>& pair : impostorDrawData)
		pair.second.impostor.Destroy();
	impostorDrawData.clear();
}
