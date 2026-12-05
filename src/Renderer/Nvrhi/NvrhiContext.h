#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>

#include <Window.h>

namespace sf::Renderer::Nvrhi
{
	constexpr nvrhi::Format DepthFormat = nvrhi::Format::D32S8; // the stencil masks contained render targets
	constexpr nvrhi::Format OffscreenColorFormat = nvrhi::Format::RGBA8_UNORM;
	constexpr uint32_t WindowSurfaceId = 0;

	/* Render target owned by the backend, Renderer::Framebuffer::id points to its id */
	struct Surface
	{
		nvrhi::TextureHandle color;
		nvrhi::TextureHandle depth;
		nvrhi::TextureHandle resolved; // single sample copy for display panels, the window resolves into the swapchain
		nvrhi::FramebufferHandle framebuffer;
		glm::uvec2 size = { 0, 0 };
		uint32_t sampleCount = 1;
		bool hasDepth = true;
	};

	bool Initialize(const Window& window, uint32_t windowSampleCount);
	void Terminate();

	/* Returns false when nothing can be drawn this frame, e.g. when the window is minimized */
	bool BeginFrame();
	void EndFrame();
	bool IsFrameActive();
	/* Records GPU work outside the frame loop, like a frame without a swapchain image.
	EndOffscreenWork submits it and waits for the GPU, so the results can be read right after */
	void BeginOffscreenWork();
	void EndOffscreenWork();
	/* During a frame or offscreen work, submits what was recorded so far and waits for the GPU, then recording goes on */
	void SubmitAndWait();
	/* Increments every frame, volatile buffers need one write per frame before they are used */
	uint64_t GetFrameIndex();

	nvrhi::IDevice* GetDevice();
	nvrhi::ICommandList* GetCommandList();

	uint32_t CreateSurface(uint32_t sampleCount, bool hasDepth);
	void DestroySurface(uint32_t surfaceId);
	/* Recreates the surface textures if the size changed, returns nullptr if there is nothing to draw to */
	Surface* GetSurface(uint32_t surfaceId, const glm::uvec2& size);
	/* Copies the multisampled color into the swapchain image (window) or the resolved texture (display panels) */
	void ResolveSurface(uint32_t surfaceId);
	nvrhi::ITexture* GetSurfaceDisplayTexture(uint32_t surfaceId);

	nvrhi::IFramebuffer* GetSwapchainFramebuffer();
}
