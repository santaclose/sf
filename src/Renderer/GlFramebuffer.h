#pragma once

#include <glad/glad.h>
#include <imgui.h>
#include <cstdint>

struct GlFramebuffer
{
	uint32_t gl_id = 0;
	uint32_t gl_colorAttachment = 0;
	uint32_t gl_depthAttachment = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t samples = 4;
	bool includeDepth = false;

	void Create(uint32_t width, uint32_t height, uint32_t samples = 4, bool includeDepth = false);
	void Delete();

	void Invalidate();
	void Resize(uint32_t width, uint32_t height);
	void SetSamples(uint32_t samples);
	void Bind(GLenum target = GL_FRAMEBUFFER);
	void Unbind(GLenum target = GL_FRAMEBUFFER);
	float GetAspectRatio();
	uint32_t getColorAttachmentID();
};