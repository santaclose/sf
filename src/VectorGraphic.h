#pragma once

#include <vector>
#include <cstdint>
#include <glm/glm.hpp>

namespace sf
{
	/* Vector equivalent of a Bitmap, shapes made of quadratic Bezier curves.
	Coordinates are in pixels with the origin at the top left corner and y going down, like in SVG */
	struct VectorGraphic
	{
		struct Curve
		{
			glm::vec2 p0, p1, p2; // start, control point, end
		};

		enum class PaintType : uint8_t
		{
			Color,
			LinearGradient,
			RadialGradient
		};

		struct GradientStop
		{
			float offset;
			glm::vec4 color;
		};

		struct Paint
		{
			PaintType type = PaintType::Color;
			glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			std::vector<GradientStop> stops; // sorted by offset
			/* Maps VectorGraphic coordinates to gradient space, where a linear gradient goes from y = 0 to y = 1
			and a radial gradient goes from the origin to a distance of 1, like NanoSVG gradients */
			glm::mat3 gradientTransform = glm::mat3(1.0f);
		};

		struct Shape
		{
			/* Closed contours filled with the nonzero rule, or the center lines of a stroke when strokeWidth > 0 */
			std::vector<Curve> curves;
			Paint paint;
			float strokeWidth = 0.0f; // strokes have round joins and caps
		};

		glm::vec2 size = { 0.0f, 0.0f };
		std::vector<Shape> shapes; // back to front
	};
}