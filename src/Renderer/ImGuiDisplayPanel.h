#pragma once
#include <imgui.h>
#include <glm/glm.hpp>

#include <Renderer/RenderTarget.h>
namespace sf
{
	class ImGuiDisplayPanel
	{
	private:
		const char* name;
		glm::uvec2 size = { 0, 0 };
		void* gl_framebuffer = nullptr;
		void* gl_framebufferMSAA = nullptr;
		bool includeDepth = false;
		uint32_t samples = 0;
		void (*drawFunction)(uint32_t, float);
		Renderer::Framebuffer framebuffer;
		Renderer::Framebuffer framebufferMSAA;
#ifdef SF_USE_NVRHI
		uint32_t surfaceId = 0;
#endif

	public:
		void Create(const char* name, void (*drawFunction)(uint32_t, float), uint32_t samples = 4, bool includeDepth = true);
		void Delete();
		void ImGuiCall(const ImGuiIO& io, bool& cursorHover, uint32_t panelId, float deltaTime);
		void SetSamples(uint32_t samples);
		Renderer::Framebuffer GetFramebufferToDraw() const { return samples > 1 ? framebufferMSAA : framebuffer; }
	};
}