#pragma once

#include <glm/glm.hpp>

#include <VectorGraphic.h>
#include <Components/Text.h>

namespace sf::GlVector
{
	/* Text and VectorGraphics are drawn with slughorn like in the NVRHI renderer, the glyphs, shapes and layout come
	from VectorShapes. anchor and topLeft are in pixels from the top left corner of the bound render target */
	void DrawText(const Text& text, const glm::vec2& anchor, const glm::vec2& renderTargetSize);
	void DrawGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const glm::vec2& renderTargetSize);
	/* right and down are the world space vectors of one VectorGraphic unit, see VectorShapes::AppendGraphicInWorld */
	void DrawGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
		float pixelsPerUnit, const glm::mat4& worldToClip);
	void InvalidateGraphic(const VectorGraphic& vectorGraphic);
	void Terminate();
}
