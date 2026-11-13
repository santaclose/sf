#pragma once

#include <imgui.h>
#include <nvrhi/nvrhi.h>

namespace sf::Renderer::Nvrhi::ImGuiRenderer
{
	bool Initialize();
	void Shutdown();
	void Render(ImDrawData* drawData, nvrhi::IFramebuffer* framebuffer);
	inline ImTextureID GetTextureId(nvrhi::ITexture* texture) { return (ImTextureID) (uintptr_t) texture; }
}
