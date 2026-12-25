#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <glm/glm.hpp>

#include <Renderer/Renderer.h>

/*
 * What the renderer needs from a graphics API. Renderer.cpp decides what gets drawn: scene traversal, culling, LOD and
 * impostor selection, particle simulation, billboard sorting, render target layout and debug drawing. GlRenderer.cpp and
 * NvrhiRenderer.cpp implement these, plus the parts of Renderer.h that are only API work: SetEnvironment,
 * InvalidateVectorGraphic and the bake target functions.
 */
namespace sf::Renderer
{
	/* Same layout as the SharedGpuData uniform block in assets/shaders/shared.h */
	struct SharedGpuData
	{
		Transform modelTransform;
		glm::mat4 cameraMatrix;
		glm::vec3 cameraPosition;
		glm::vec2 renderTargetSize;
	};
	static_assert(sizeof(Transform) == 8 * sizeof(float), "The shaders read the model transform as position, rotation xyzw and scale");
	/* Backends upload it before drawing when it changed */
	const SharedGpuData& GetSharedGpuData();

	/* Position and UV, the layout of the 4 vertices given to DrawBitmapQuad */
	const Buffer::Layout& GetQuadVertexLayout();

	enum class DepthMode
	{
		Write,        // depth tested with less, writes depth
		TestOnly,     // depth tested with less, does not write depth, for transparent draws
		MatchExisting // only where the depth equals what's already there, does not write depth
	};

	enum class StencilMode
	{
		None,
		SkipMasked // only draws where the stencil is 0
	};

	/* What part of the material's shaders a draw runs */
	enum class ShaderPart
	{
		Full,
		Bake,    // only ImpostorBake if the fragment shader has it, for impostor atlases
		Impostor // assets/shaders/impostor on a quad, then ImpostorDraw if the fragment shader has it
	};

	/* One indexed draw of a MeshData index range with a material, model transform from SharedGpuData */
	struct PieceDraw
	{
		const Material* material = nullptr;
		ShaderPart shaderPart = ShaderPart::Full;
		const MeshData* meshData = nullptr;
		uint32_t drawStart = 0; // in indices
		uint32_t drawEnd = 0;
		uint32_t instanceCount = 1;
		const std::unordered_map<std::string, UniformData>* uniformOverrides = nullptr;
		/* The ones ShaderPart::Impostor needs besides the material's, which they replace if the names are the same */
		const std::unordered_map<std::string, Uniform>* impostorUniforms = nullptr;
		/* Binds the skinning transforms from UpdateSkinningBuffer and sets the animate uniform */
		const SkeletonData* skeletonData = nullptr;
		/* A particle buffer layout changes the shader, so it is part of the material's key even without a particle buffer */
		Buffer::Layout particleBufferLayout = 0u;
		/* Binds the buffer from CreateParticleBuffer after the material's buffers, and sets PARTICLE_CYCLE_TIME and PARTICLE_LIFETIME */
		uint32_t particleSystemId = ~0u;
		float particleCycleTime = 0.0f;
		float particleLifetime = 0.0f;
		DepthMode depthMode = DepthMode::Write;
	};

	namespace Backend
	{
		/* Called after the window render target is added */
		bool Initialize(const Window& window, const Game::InitData& gameInitData);
		void Terminate();

		/* Around everything drawn to a framebuffer in DrawFramebuffer, it is skipped if Begin returns false */
		bool BeginFramebuffer(const Framebuffer& framebuffer);
		void EndFramebuffer(const Framebuffer& framebuffer);

		/* In framebuffer pixels with y going up like glViewport */
		void SetViewport(const RenderTarget& renderTarget, const glm::uvec2& topLeft, const glm::uvec2& bottomRight);
		/* Clears the bound render target's rectangle with its clear color */
		void Clear(const RenderTarget& renderTarget, bool clearDepth);

		/* Render targets contained in the one a camera draws to are masked out with the stencil buffer */
		bool CanMaskRenderTargets(const RenderTarget& renderTarget);
		/* Sets the stencil to 0, called with the outer render target bound */
		void ClearStencil();
		/* Sets the stencil to 1 in the bound render target's rectangle */
		void WriteStencilMask();
		void SetStencilMode(StencilMode stencilMode);
		/* After the cameras, before the 2D elements */
		void BeginScreenSpace();

		/* OpenGL clip space depth goes from -1 to 1, a backend going from 0 to 1 remaps it */
		glm::mat4 GetClipSpaceCorrection();
		void DrawSkybox(const glm::mat4& cameraView, const glm::mat4& cameraProjection);

		void DrawPiece(const PieceDraw& draw);
		void DrawMeshShading(const Material* material);
		void UpdateSkinningBuffer(const SkeletonData* skeletonData);
		void CreateParticleBuffer(uint32_t particleSystemId, const uint8_t* particles, uint32_t byteSize);
		void UpdateParticleBuffer(uint32_t particleSystemId, const uint8_t* data, uint32_t byteOffset, uint32_t byteSize);
		void DestroyParticleBuffer(uint32_t particleSystemId);

		/* vertices are 4 laid out as GetQuadVertexLayout, indexed 0 1 2 2 3 0. On screen positions are in pixels and nothing is
		depth tested. In world the quad is depth tested without writing depth and the bitmap is sampled with mipmaps */
		void DrawBitmapQuad(const Bitmap* bitmap, const uint8_t* vertices, bool inWorld);
		void DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const glm::vec2& renderTargetSize);
		void DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
			float pixelsPerUnit, const glm::mat4& worldToClip, const glm::vec2& renderTargetSize);
		void DrawText(const Text& text, const glm::vec2& anchor, const glm::vec2& renderTargetSize);
		void DrawDebugLines(const std::vector<Debug::LineVertex>& lines);

		/* DrawBakeMesh's pieces go between these, the viewport is in pixels from the target's top left */
		void BeginBakeDraw(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize);
		void EndBakeDraw();

		/* Return whether there was GPU data to drop */
		bool InvalidateMeshData(const MeshData& meshData);
		bool InvalidateSkeletonData(const SkeletonData& skeletonData);
		bool InvalidateMaterial(const Material& material);
		/* Drops the bitmap's texture from every material that drew with it */
		void InvalidateMaterialBitmap(const Bitmap& bitmap);
	}
}
