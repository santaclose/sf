#pragma once

#include <string>
#include <glm/glm.hpp>
#include <Alignment.h>

namespace sf {

	struct Text
	{
		const char* fontPath;
		const char* string;
		glm::vec4 color;
		float size = 1.0f;
		Alignment alignmentH = Alignment::Left;
		Alignment alignmentV = Alignment::Top;
		uint32_t renderTargetId = 0;
		glm::vec4 outlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
		float outlineWidth = 0.0f; // in em like the glyphs, 0 disables it

		Text() = default;
		inline Text(const char* fontPath, const char* string, const glm::vec4& color, float size)
		{
			this->fontPath = fontPath;
			this->string = string;
			this->color = color;
			this->size = size;
		}
	};
}