#include <Renderer/ImGuiDisplayPanel.h>

#include "GlFramebuffer.h"
#include <glad/glad.h>
#include <iostream>
#include <cstdint>

inline bool operator!=(const ImVec2& a, const ImVec2& b)
{
	return a.x != b.x || a.y != b.y;
}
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
	GlFramebuffer* fbmsaa = nullptr;
	GlFramebuffer* fb = nullptr;
	this->name = name;
	this->drawFunction = drawFunction;
	this->includeDepth = includeDepth;
	this->samples = samples;
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	if (samples > 1)
	{
		fbmsaa = new GlFramebuffer();
		gl_framebufferMSAA = (void*) fbmsaa;
		fbmsaa->Create(0, 0, samples, includeDepth);

		framebufferMSAA.id = &fbmsaa->gl_id;
		framebufferMSAA.size = &size;
		framebufferMSAA.hasDepth = includeDepth;
	}
	fb = new GlFramebuffer();
	gl_framebuffer = (void*) fb;
	fb->Create(0, 0, 1, includeDepth);

	framebuffer.id = &fb->gl_id;
	framebuffer.size = &size;
	framebuffer.hasDepth = includeDepth;
}

void sf::ImGuiDisplayPanel::Delete()
{
	GlFramebuffer* fbmsaa = (GlFramebuffer*) gl_framebufferMSAA;
	GlFramebuffer* fb = (GlFramebuffer*) gl_framebuffer;
	delete fb;
	if (fbmsaa != nullptr)
		delete fbmsaa;
}

void sf::ImGuiDisplayPanel::ImGuiCall(const ImGuiIO& io, bool& cursorHover, uint32_t panelId, float deltaTime)
{
	GlFramebuffer* fbmsaa = (GlFramebuffer*) gl_framebufferMSAA;
	GlFramebuffer* fb = (GlFramebuffer*) gl_framebuffer;

	cursorHover = false;
	ImGui::Begin(name);

	if (ImGui::IsMouseHoveringRect(
			ImGui::GetWindowContentRegionMin() + ImGui::GetWindowPos(),
			ImGui::GetWindowContentRegionMax() + ImGui::GetWindowPos()))
	{
		ImVec2 mousePos = io.MousePos - ImGui::GetWindowContentRegionMin() - ImGui::GetWindowPos();
		glm::vec2 mp = glm::vec2(mousePos.x, mousePos.y);
		cursorHover = true;
	}
	ImVec2 avail = ImGui::GetContentRegionAvail();
	glm::uvec2 currentSize(
		std::max(0, (int)avail.x),
		std::max(0, (int)avail.y)
	);
	if (currentSize != size)
	{
		size = currentSize;
		if (samples > 1)
			fbmsaa->Resize(size.x, size.y);
		fb->Resize(size.x, size.y);
	}

	drawFunction(panelId, deltaTime);
	if (samples > 1)
	{
		fbmsaa->Unbind();

		fb->Bind(GL_DRAW_FRAMEBUFFER);
		fbmsaa->Bind(GL_READ_FRAMEBUFFER);
		glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		fbmsaa->Unbind(GL_READ_FRAMEBUFFER);
		fb->Unbind(GL_DRAW_FRAMEBUFFER);
	}
	else
		fb->Unbind();
	uint32_t textureID = fb->getColorAttachmentID();
	ImVec2 sizeFloats = { (float) size.x, (float) size.y };
	ImGui::Image((void*)textureID, sizeFloats, ImVec2(0, 1), ImVec2(1, 0));
	ImGui::End();
}

void sf::ImGuiDisplayPanel::SetSamples(uint32_t samples)
{
	GlFramebuffer* fbmsaa = (GlFramebuffer*) gl_framebufferMSAA;

	this->samples = samples;
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	if (samples > 1)
	{
		if (fbmsaa == nullptr)
		{
			fbmsaa = new GlFramebuffer();
			gl_framebufferMSAA = (void*) fbmsaa;
			fbmsaa->Create(0, 0, samples, includeDepth);

			framebufferMSAA.id = &fbmsaa->gl_id;
			framebufferMSAA.size = &size;
			framebufferMSAA.hasDepth = includeDepth;
		}
		fbmsaa->SetSamples(samples);
	}
}