#pragma once

#include <Renderer/RenderTarget.h>
#include <Renderer/DebugDraw.h>

#include <Game.h>

#include <Scene/Scene.h>
#include <Scene/Entity.h>

#include <Components/Base.h>
#include <Components/Mesh.h>
#include <Components/SkinnedMesh.h>
#include <Components/Transform.h>
#include <Components/ScreenCoordinates.h>
#include <Components/BitmapImage.h>
#include <Components/VectorImage.h>
#include <Components/BitmapBillboard.h>
#include <Components/VectorBillboard.h>
#include <Components/Text.h>
#include <Components/ParticleSystem.h>
#include <Components/Camera.h>

#include <Window.h>
#include <Material.h>

#include <Bitmap.h>

namespace sf::Renderer {

	struct Stats
	{
		uint32_t meshTriangles = 0u;
		uint32_t meshQuads = 0u;
		uint32_t skinnedMeshTriangles = 0u;
	};

	std::vector<RenderTarget>& GetRenderTargets();

	bool Initialize(const Window& window, const Game::InitData& gameInitData);

	void BindRenderTarget(uint32_t renderTargetId);
	void Clear(bool clearDepth);
	void BindCamera(const Camera& camera, const Transform& cameraTransform);
	Stats FrameEnd();

	void SetEnvironment(const std::string& hdrFilePath, DataType hdrDataType = DataType::f16);

	void DrawMeshShading(const Mesh& mesh, const Transform& transform);
	void DrawMesh(const Mesh& mesh, const Transform& transform);
	void DrawSkinnedMesh(const SkinnedMesh& mesh, const Transform& transform);
	void DrawParticleSystem(const ParticleSystem& particleSystem, const Transform& transform, float deltaTime);
	void DrawBitmapBillboard(const BitmapBillboard& bitmapBillboard, const Transform& transform);
	void DrawVectorBillboard(const VectorBillboard& vectorBillboard, const Transform& transform);

	void DrawBitmapImage(const BitmapImage& bitmapImage, const ScreenCoordinates& screenCoordinates);
	void DrawVectorImage(const VectorImage& vectorImage, const ScreenCoordinates& screenCoordinates);
	void DrawText(const Text& text, const ScreenCoordinates& screenCoordinates);

	Debug::Config& AccessDebugConfig();

	// void DrawScene(Scene* scene, float deltaTime);
	void DrawFramebuffer(const Framebuffer& framebuffer, float deltaTime);

	/* Baking draws into offscreen targets, outside the frame loop like from Game::Initialize, or during a frame like the
	impostors baked when first drawn. Clear and draw calls go between these, EndBake submits the work and waits for the GPU */
	void BeginBake();
	void EndBake();

	/* RGBA8 color and depth. Alpha to coverage needs more than one sample to cut out anything in OpenGL,
	ReadBakeTarget resolves the samples */
	uint32_t CreateBakeTarget(const glm::uvec2& size, uint32_t sampleCount = 4);
	void DestroyBakeTarget(uint32_t bakeTargetId);
	void ClearBakeTarget(uint32_t bakeTargetId, const glm::vec4& color = glm::vec4(0.0f), bool clearDepth = true);
	/* Draws every piece of the mesh's source MeshData into the viewport rectangle, in pixels from the target's top left.
	There's no frustum culling or LOD selection. materialOverride replaces every piece's material, e.g. for a normal pass.
	matchDepth only draws where the depth equals what's already there without writing it, so an override pass
	drawn after the normal one keeps its alpha tested cutouts.
	skipImpostorPart leaves out ImpostorDraw in the materials' fragment shaders */
	void DrawBakeMesh(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize,
		const Camera& camera, const Transform& cameraTransform, const Mesh& mesh, const Transform& meshTransform,
		const Material* materialOverride = nullptr, bool matchDepth = false, bool skipImpostorPart = false);
	/* Call after EndBake. Fills a u8 4 channel bitmap the size of the target, bottom row first like the rest of Bitmap.
	During a frame it submits the frame's work recorded so far and waits for it */
	void ReadBakeTarget(uint32_t bakeTargetId, Bitmap& outBitmap);

	void InvalidateMeshData(const MeshData& meshData);
	void InvalidateSkeletonData(const SkeletonData& skeletonData);
	void InvalidateLODGroup(const LODGroup& lodGroup);
	/* Keeps the textures of its bitmaps, other materials can be using them */
	void InvalidateMaterial(const Material& material);
	/* Call after changing a bitmap, and before destroying one that was drawn since another can end up at the same address.
	Everything drawing with it shares its texture, which is uploaded again the next time it's used */
	void InvalidateBitmap(const Bitmap& bitmap);
	void InvalidateVectorGraphic(const VectorGraphic& vectorGraphic);

	void Terminate();
}