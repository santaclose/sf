#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <slughorn/slughorn.hpp>

#include <VectorGraphic.h>
#include <Components/Text.h>

/* The renderer independent part of drawing text and VectorGraphics with slughorn: glyphs and shapes are built into
a slughorn::Atlas, and the quads covering them become Vertices for slug.vert.glsl and slug.frag.glsl.
Each renderer uploads the atlas textures and draws the vertices */
namespace sf::Renderer::VectorShapes
{
	/* The shader hardcodes the texel row length, see TEX_WIDTH in slug.frag.glsl */
	constexpr uint32_t AtlasTextureWidth = 512;
	/* Glyph outlines are baked into the font atlas for this width, wider Text::outlineWidth values are clamped */
	constexpr float MaxOutlineWidthEm = 0.15f;

	struct Vertex
	{
		glm::vec3 position;
		glm::vec2 emCoord;
		glm::vec4 color;
		glm::vec4 bandTransform;
		glm::vec4 shapeData;
		glm::vec4 gradientX;
		glm::vec4 gradientY;
		float strokeRadius;
	};

	/* How a shape is painted, the gradient rows map em coordinates to gradient space */
	struct ShapePaint
	{
		glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		glm::vec4 gradientX = { 0.0f, 0.0f, 0.0f, 0.0f };
		glm::vec4 gradientY = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	struct Glyph
	{
		bool hasShape = false;
		slughorn::Atlas::Shape shape;
		bool hasOutlineShape = false;
		slughorn::Atlas::Shape outlineShape; // the same curves as a stroke, only built for outlined text
		float advance = 0.0f; // all in em
		float minX = 0.0f;
		float maxX = 0.0f;
	};

	struct Font
	{
		std::unordered_map<uint32_t, Glyph> glyphs; // by codepoint
		Glyph missingGlyph;
	};

	struct GraphicShape
	{
		slughorn::Atlas::Shape shape;
		ShapePaint paint;
	};

	struct Graphic
	{
		float emPerUnit = 1.0f; // VectorGraphic coordinates times this are em
		std::vector<GraphicShape> shapes;
	};

	bool ReadFile(const std::string& filePath, std::string& contents);

	/* Builds atlas with the font's glyphs, withOutlines also adds every glyph as a stroke for outlined text */
	bool BuildFont(const char* fontPath, bool withOutlines, slughorn::Atlas& atlas, Font& font);
	void BuildGraphic(const VectorGraphic& vectorGraphic, slughorn::Atlas& atlas, Graphic& graphic);

	/* Positions are in pixels from the top left corner of the render target */
	void AppendText(const Text& text, const Font& font, const glm::vec2& anchor, std::vector<Vertex>& vertices);
	void AppendGraphic(const Graphic& graphic, const glm::vec2& topLeft, float scale, std::vector<Vertex>& vertices);
	/* right and down are the world space vectors of one VectorGraphic unit, pixelsPerUnit is roughly how many pixels
	a VectorGraphic unit covers, it widens the quads so the antialiased edges are not cut */
	void AppendGraphicInWorld(const Graphic& graphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down, float pixelsPerUnit,
		std::vector<Vertex>& vertices);

	/* Maps render target pixels with y going down to clip space */
	glm::mat4 PixelsToClip(const glm::vec2& renderTargetSize);
}
