#pragma once

#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>

#include <BezierList.h>
#include <Components/Text.h>

namespace sf::Renderer::Nvrhi
{
	/* Where vector shapes are drawn, positions are in pixels from the top left corner of the viewport */
	struct VectorTarget
	{
		nvrhi::IFramebuffer* framebuffer;
		nvrhi::Viewport viewport;
		glm::vec2 size;
	};

	/* Text and BezierLists are drawn with slughorn, which evaluates the curves per pixel so they stay sharp at any size.
	Glyphs come from stb_truetype and are laid out like the OpenGL renderer's sebtext */
	void DrawVectorText(const Text& text, const glm::vec2& anchor, const VectorTarget& target);
	void DrawBezierList(const BezierList& bezierList, const glm::vec2& topLeft, float scale, const VectorTarget& target);

	/* Atlases are cached by BezierList pointer, call when one changes or is destroyed */
	void InvalidateBezierList(const BezierList& bezierList);
	void TerminateVector();
}