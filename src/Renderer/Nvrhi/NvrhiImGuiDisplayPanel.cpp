#include <Renderer/ImGuiDisplayPanel.h>

#include <cassert>
#include <cstdint>
#include <algorithm>

#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiImGui.h>

inline ImVec2 operator+(const ImVec2& a, const ImVec2& b)
{
	return ImVec2(a.x + b.x, a.y + b.y);
}
inline ImVec2 operator-(const ImVec2& a, const ImVec2& b)
{
	return ImVec2(a.x - b.x, a.y - b.y);
}

void sf::ImGuiDisplayPanel::Create(const char* name, void (*drawFunction)(uint32_t, float), uint32_t samples, bool includeDepth)
{
	assert(drawFunction != nullptr);
	this->name = name;
	this->drawFunction = drawFunction;
	this->includeDepth = includeDepth;
	this->samples = samples;
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	surfaceId = Renderer::Nvrhi::CreateSurface(samples, includeDepth);

	/* One surface handles both, it resolves itself when it is multisampled */
	framebuffer.id = &surfaceId;
	framebuffer.size = &size;
	framebuffer.hasDepth = includeDepth;
	framebufferMSAA = framebuffer;
}

void sf::ImGuiDisplayPanel::Delete()
{
	Renderer::Nvrhi::DestroySurface(surfaceId);
}

void sf::ImGuiDisplayPanel::ImGuiCall(const ImGuiIO& io, bool& cursorHover, uint32_t panelId, float deltaTime)
{
	cursorHover = false;
	ImGui::Begin(name);

	if (ImGui::IsMouseHoveringRect(
			ImGui::GetWindowContentRegionMin() + ImGui::GetWindowPos(),
			ImGui::GetWindowContentRegionMax() + ImGui::GetWindowPos()))
		cursorHover = true;
	ImVec2 avail = ImGui::GetContentRegionAvail();
	size = glm::uvec2(
		std::max(0, (int)avail.x),
		std::max(0, (int)avail.y)
	);

	drawFunction(panelId, deltaTime);
	nvrhi::ITexture* texture = Renderer::Nvrhi::GetSurfaceDisplayTexture(surfaceId);
	if (texture != nullptr && size.x > 0 && size.y > 0)
	{
		ImVec2 sizeFloats = { (float) size.x, (float) size.y };
		/* Unlike OpenGL the first row is the top of the image */
		ImGui::Image(Renderer::Nvrhi::ImGuiRenderer::GetTextureId(texture), sizeFloats, ImVec2(0, 0), ImVec2(1, 1));
	}
	ImGui::End();
}

void sf::ImGuiDisplayPanel::SetSamples(uint32_t samples)
{
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	if (samples == this->samples)
		return;
	this->samples = samples;
	Renderer::Nvrhi::DestroySurface(surfaceId);
	surfaceId = Renderer::Nvrhi::CreateSurface(samples, includeDepth);
}
