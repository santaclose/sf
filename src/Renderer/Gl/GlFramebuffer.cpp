#include "GlFramebuffer.h"
#include <iostream>

void GlFramebuffer::Create(uint32_t width, uint32_t height, uint32_t samples, bool includeDepth)
{
	this->width = width;
	this->height = height;
	this->samples = samples;
	this->includeDepth = includeDepth;
	if (width > 0 && height > 0)
		Invalidate();
}

void GlFramebuffer::Delete()
{
	if (gl_id != 0)
	{
		glDeleteFramebuffers(1, &gl_id);
		glDeleteTextures(1, &gl_colorAttachment);
		if (includeDepth)
		{
			if (samples == 1)
				glDeleteRenderbuffers(1, &gl_depthAttachment);
			else
				glDeleteTextures(1, &gl_depthAttachment);
		}
	}
	gl_id = 0;
	gl_colorAttachment = 0;
	gl_depthAttachment = 0;
}

void GlFramebuffer::Invalidate()
{
	Delete();

	glCreateFramebuffers(1, &gl_id);
	glBindFramebuffer(GL_FRAMEBUFFER, gl_id);

	if (samples == 1)
		glCreateTextures(GL_TEXTURE_2D, 1, &gl_colorAttachment);
	else
		glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &gl_colorAttachment);
	if (includeDepth)
	{
		if (samples == 1)
			glGenRenderbuffers(1, &gl_depthAttachment);
		else
			glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &gl_depthAttachment);
	}

	if (samples == 1)
	{
		glBindTexture(GL_TEXTURE_2D, gl_colorAttachment);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl_colorAttachment, 0);
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, gl_colorAttachment);
		glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, GL_RGB, width, height, GL_TRUE);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, gl_colorAttachment, 0);
	}

	if (includeDepth)
	{
		if (samples == 1)
		{
			glBindRenderbuffer(GL_RENDERBUFFER, gl_depthAttachment);
			glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gl_depthAttachment);
		}
		else
		{
			glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, gl_depthAttachment);
			glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, GL_DEPTH24_STENCIL8, width, height, GL_TRUE);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, gl_depthAttachment, 0);
		}
	}

	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		std::cout << "[GlFramebuffer] Error creating multisample framebuffer with width " << width << " and height " << height << std::endl;

	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void GlFramebuffer::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
		return;
	this->width = width;
	this->height = height;
	Invalidate();
}

void GlFramebuffer::SetSamples(uint32_t samples)
{
	this->samples = samples;
	assert(samples == 1 || samples == 2 || samples == 4 || samples == 8);
	if (width > 0 && height > 0)
		Invalidate();
}

void GlFramebuffer::Bind(GLenum target)
{
	assert(target == GL_READ_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER || target == GL_FRAMEBUFFER);
	glBindFramebuffer(target, gl_id);
	if (target != GL_READ_FRAMEBUFFER)
		glViewport(0, 0, width, height);
}

void GlFramebuffer::Unbind(GLenum target)
{
	assert(target == GL_READ_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER || target == GL_FRAMEBUFFER);
	glBindFramebuffer(target, 0);
}

float GlFramebuffer::GetAspectRatio()
{
	return (float) width / (float) height;
}

uint32_t GlFramebuffer::getColorAttachmentID()
{
	return gl_colorAttachment;
}
