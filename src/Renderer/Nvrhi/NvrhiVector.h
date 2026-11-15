#pragma once

#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>

#include <VectorGraphic.h>
#include <Components/Text.h>
#include <Renderer/Nvrhi/NvrhiMaterial.h>

namespace sf::Renderer::Nvrhi
{
	/* Where vector shapes are drawn, positions are in pixels from the top left corner of the viewport */
	struct VectorTarget
	{
		nvrhi::IFramebuffer* framebuffer;
		nvrhi::Viewport viewport;
		glm::vec2 size;
	};

	/* Text and VectorGraphics are drawn with slughorn, which evaluates the curves per pixel so they stay sharp at any size.
	Glyphs come from stb_truetype and are laid out like the OpenGL renderer's sebtext */
	void DrawVectorText(const Text& text, const glm::vec2& anchor, const VectorTarget& target);
	void DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const VectorTarget& target);
	/* Draws in world space, depth tested without writing depth. right and down are the world space vectors of one VectorGraphic unit,
	pixelsPerUnit is roughly how many pixels a VectorGraphic unit covers, it widens the quads so the antialiased edges are not cut */
	void DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
		float pixelsPerUnit, const glm::mat4& worldToClip, NvrhiStencilMode stencilMode, const VectorTarget& target);

	/* Atlases are cached by VectorGraphic pointer, call when one changes or is destroyed */
	void InvalidateVectorGraphic(const VectorGraphic& vectorGraphic);
	void TerminateVector();
}