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
	m_name = name;
	m_drawFunction = drawFunction;
	m_includeDepth = includeDepth;
	m_samples = samples;
	assert(m_samples == 1 || m_samples == 2 || m_samples == 4 || m_samples == 8);
	m_surfaceId = Renderer::Nvrhi::CreateSurface(m_samples, m_includeDepth);

	/* One surface handles both, it resolves itself when it is multisampled */
	m_framebuffer.id = &m_surfaceId;
	m_framebuffer.size = &m_size;
	m_framebuffer.hasDepth = m_includeDepth;
	m_framebufferMSAA = m_framebuffer;
}

void sf::ImGuiDisplayPanel::Delete()
{
	Renderer::Nvrhi::DestroySurface(m_surfaceId);
}

void sf::ImGuiDisplayPanel::ImGuiCall(const ImGuiIO& io, bool& cursorHover, uint32_t panelId, float deltaTime)
{
	cursorHover = false;
	ImGui::Begin(m_name);

	if (ImGui::IsMouseHoveringRect(
			ImGui::GetWindowContentRegionMin() + ImGui::GetWindowPos(),
			ImGui::GetWindowContentRegionMax() + ImGui::GetWindowPos()))
		cursorHover = true;
	ImVec2 avail = ImGui::GetContentRegionAvail();
	m_size = glm::uvec2(
		std::max(0, (int)avail.x),
		std::max(0, (int)avail.y)
	);

	m_drawFunction(panelId, deltaTime);
	nvrhi::ITexture* texture = Renderer::Nvrhi::GetSurfaceDisplayTexture(m_surfaceId);
	if (texture != nullptr && m_size.x > 0 && m_size.y > 0)
	{
		ImVec2 sizeFloats = { (float) m_size.x, (float) m_size.y };
		/* Unlike OpenGL the first row is the top of the image */
		ImGui::Image(Renderer::Nvrhi::ImGuiRenderer::GetTextureId(texture), sizeFloats, ImVec2(0, 0), ImVec2(1, 1));
	}
	ImGui::End();
}

void sf::ImGuiDisplayPanel::SetSamples(uint32_t samples)
{
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	if (samples == m_samples)
		return;
	m_samples = samples;
	Renderer::Nvrhi::DestroySurface(m_surfaceId);
	m_surfaceId = Renderer::Nvrhi::CreateSurface(m_samples, m_includeDepth);
}
