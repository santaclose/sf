#include "VectorShapes.h"

#include <fstream>
#include <iostream>
#include <iterator>

#include <stb_truetype.h>

#include <Alignment.h>

namespace sf::Renderer::VectorShapes
{
	namespace
	{
		/* Text layout, in em */
		constexpr float SpaceSizeEm = 0.333f;
		constexpr float LineHeightEm = 1.3f;
		constexpr float GlyphBoundsPaddingEm = 0.005f;
		constexpr uint8_t OutlineKeyMask = 1;

		enum class PaintType
		{
			Color = 0,
			LinearGradient = 1,
			RadialGradient = 2
		};

		/* Builds a glyph from stb_truetype's outline, which closes every contour and is in font units with y going up,
		with a stroke radius the same contours are added again as the glyph's outline */
		bool AddGlyphShape(const stbtt_fontinfo& fontInfo, int glyphIndex, float emPerUnit, float outlineRadius, slughorn::Atlas& atlas)
		{
			stbtt_vertex* vertices = nullptr;
			int vertexCount = stbtt_GetGlyphShape(&fontInfo, glyphIndex, &vertices);
			slughorn::Atlas::ShapeInfo shapeInfo;
			slughorn::CurveDecomposer decomposer(shapeInfo.curves);
			for (int i = 0; i < vertexCount; i++)
			{
				const stbtt_vertex& v = vertices[i];
				slughorn::Point point = { v.x * emPerUnit, v.y * emPerUnit };
				slughorn::Point control = { v.cx * emPerUnit, v.cy * emPerUnit };
				switch (v.type)
				{
				case STBTT_vmove: decomposer.close(); decomposer.moveTo(point); break;
				case STBTT_vline: decomposer.lineTo(point); break;
				case STBTT_vcurve: decomposer.quadTo(control, point); break;
				case STBTT_vcubic: decomposer.cubicTo(control, { v.cx1 * emPerUnit, v.cy1 * emPerUnit }, point); break;
				}
			}
			decomposer.close();
			stbtt_FreeShape(&fontInfo, vertices);
			if (shapeInfo.curves.empty())
				return false;
			atlas.addShape(slughorn::Key((uint32_t) glyphIndex), shapeInfo);
			if (outlineRadius > 0.0f)
			{
				shapeInfo.strokeRadius = outlineRadius;
				atlas.addShape(slughorn::Key((uint32_t) glyphIndex, OutlineKeyMask), shapeInfo);
			}
			return true;
		}

		ShapePaint ConvertPaint(const VectorGraphic::Paint& paint, float unitsPerEm, slughorn::Atlas& atlas)
		{
			ShapePaint shapePaint;
			if (paint.type == VectorGraphic::PaintType::Color || paint.stops.empty())
			{
				shapePaint.color = paint.color;
				return shapePaint;
			}
			slughorn::GradientInfo gradientInfo;
			for (const VectorGraphic::GradientStop& stop : paint.stops)
				gradientInfo.stops.push_back({ stop.offset, { stop.color.r, stop.color.g, stop.color.b, stop.color.a } });
			uint32_t gradientRow = atlas.addGradient(gradientInfo) - 1;
			/* The shader works in em, scale em back to VectorGraphic coordinates first */
			glm::mat3 emToGradient = paint.gradientTransform * glm::mat3(
				unitsPerEm, 0.0f, 0.0f,
				0.0f, unitsPerEm, 0.0f,
				0.0f, 0.0f, 1.0f);
			PaintType paintType = paint.type == VectorGraphic::PaintType::LinearGradient ? PaintType::LinearGradient : PaintType::RadialGradient;
			shapePaint.gradientX = glm::vec4(emToGradient[0][0], emToGradient[1][0], emToGradient[2][0], (float) gradientRow);
			shapePaint.gradientY = glm::vec4(emToGradient[0][1], emToGradient[1][1], emToGradient[2][1], (float) paintType);
			return shapePaint;
		}

		/* Two triangles covering the shape bounds plus a pixel for antialiasing,
		emX and emY are the position offsets of one em along each axis and can flip it */
		void AppendShape(const slughorn::Atlas::Shape& shape, const ShapePaint& paint, const glm::vec3& origin, const glm::vec3& emX, const glm::vec3& emY,
			float pixelsPerEm, float strokeRadius, std::vector<Vertex>& vertices)
		{
			if (pixelsPerEm <= 0.0f)
				return;
			float expand = 1.0f / pixelsPerEm;
			glm::vec2 emMin = glm::vec2(shape.bearing.x, shape.bearing.y - shape.height) - expand;
			glm::vec2 emMax = glm::vec2(shape.bearing.x + shape.width, shape.bearing.y) + expand;
			const glm::vec2 corners[4] = { emMin, { emMax.x, emMin.y }, emMax, { emMin.x, emMax.y } };

			Vertex vertex;
			vertex.color = paint.color;
			vertex.bandTransform = glm::vec4(shape.bandScaleX, shape.bandScaleY, shape.bandOffsetX, shape.bandOffsetY);
			vertex.shapeData = glm::vec4((float) shape.bandTexX, (float) shape.bandTexY, (float) shape.bandMaxX, (float) shape.bandMaxY);
			vertex.gradientX = paint.gradientX;
			vertex.gradientY = paint.gradientY;
			vertex.strokeRadius = strokeRadius;
			for (uint32_t corner : { 0, 1, 2, 0, 2, 3 })
			{
				vertex.emCoord = corners[corner];
				vertex.position = origin + emX * corners[corner].x + emY * corners[corner].y;
				vertices.push_back(vertex);
			}
		}
	}
}

bool sf::Renderer::VectorShapes::ReadFile(const std::string& filePath, std::string& contents)
{
	std::ifstream ifs(filePath, std::ios::binary);
	if (ifs.fail())
	{
		std::cout << "[VectorShapes] Could not read file: " << filePath << std::endl;
		return false;
	}
	contents.assign((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
	return true;
}

bool sf::Renderer::VectorShapes::BuildFont(const char* fontPath, bool withOutlines, slughorn::Atlas& atlas, Font& font)
{
	std::string ttf;
	stbtt_fontinfo fontInfo;
	if (!ReadFile(fontPath, ttf) ||
		!stbtt_InitFont(&fontInfo, (const unsigned char*) ttf.data(), stbtt_GetFontOffsetForIndex((const unsigned char*) ttf.data(), 0)))
	{
		std::cout << "[VectorShapes] Could not load font: " << fontPath << std::endl;
		return false;
	}
	float emPerUnit = stbtt_ScaleForMappingEmToPixels(&fontInfo, 1.0f);

	/* Text strings are bytes, glyph 0 is the font's missing glyph */
	std::vector<std::pair<uint32_t, int>> codepointGlyphs = { { ~0u, 0 } };
	for (uint32_t codepoint = 33; codepoint < 256; codepoint++)
	{
		int glyphIndex = stbtt_FindGlyphIndex(&fontInfo, (int) codepoint);
		if (glyphIndex != 0 && (codepoint < 127 || codepoint > 160))
			codepointGlyphs.push_back({ codepoint, glyphIndex });
	}

	std::unordered_map<int, bool> glyphHasShape;
	for (const std::pair<uint32_t, int>& codepointGlyph : codepointGlyphs)
		if (glyphHasShape.find(codepointGlyph.second) == glyphHasShape.end())
			glyphHasShape[codepointGlyph.second] = AddGlyphShape(fontInfo, codepointGlyph.second, emPerUnit, withOutlines ? MaxOutlineWidthEm : 0.0f, atlas);
	atlas.build();

	for (const std::pair<uint32_t, int>& codepointGlyph : codepointGlyphs)
	{
		Glyph glyph;
		int advance, leftSideBearing, x0, y0, x1, y1;
		stbtt_GetGlyphHMetrics(&fontInfo, codepointGlyph.second, &advance, &leftSideBearing);
		glyph.advance = advance * emPerUnit;
		if (stbtt_GetGlyphBox(&fontInfo, codepointGlyph.second, &x0, &y0, &x1, &y1))
		{
			glyph.minX = x0 * emPerUnit;
			glyph.maxX = x1 * emPerUnit;
		}
		if (glyphHasShape[codepointGlyph.second])
		{
			std::optional<slughorn::Atlas::Shape> shape = atlas.getShape(slughorn::Key((uint32_t) codepointGlyph.second));
			glyph.hasShape = shape.has_value();
			if (shape)
				glyph.shape = *shape;
			std::optional<slughorn::Atlas::Shape> outlineShape = atlas.getShape(slughorn::Key((uint32_t) codepointGlyph.second, OutlineKeyMask));
			glyph.hasOutlineShape = outlineShape.has_value();
			if (outlineShape)
				glyph.outlineShape = *outlineShape;
		}
		if (codepointGlyph.first == ~0u)
			font.missingGlyph = glyph;
		else
			font.glyphs[codepointGlyph.first] = glyph;
	}
	printf("[VectorShapes] Loaded font %s with %u glyphs\n", fontPath, (uint32_t) font.glyphs.size());
	return true;
}

void sf::Renderer::VectorShapes::BuildGraphic(const VectorGraphic& vectorGraphic, slughorn::Atlas& atlas, Graphic& graphic)
{
	/* Normalized to the width like slughorn's own SVG loader */
	float unitsPerEm = glm::max(vectorGraphic.size.x, 1e-6f);
	graphic.emPerUnit = 1.0f / unitsPerEm;
	std::vector<ShapePaint> paints;
	std::vector<uint32_t> keys;
	for (uint32_t i = 0; i < vectorGraphic.shapes.size(); i++)
	{
		const VectorGraphic::Shape& shape = vectorGraphic.shapes[i];
		if (shape.curves.empty())
			continue;
		slughorn::Atlas::ShapeInfo shapeInfo;
		shapeInfo.curves.reserve(shape.curves.size());
		for (const VectorGraphic::Curve& curve : shape.curves)
			shapeInfo.curves.push_back(slughorn::Atlas::Curve::quad(
				{ curve.p0.x * graphic.emPerUnit, curve.p0.y * graphic.emPerUnit },
				{ curve.p1.x * graphic.emPerUnit, curve.p1.y * graphic.emPerUnit },
				{ curve.p2.x * graphic.emPerUnit, curve.p2.y * graphic.emPerUnit }));
		shapeInfo.strokeRadius = shape.strokeWidth * 0.5f * graphic.emPerUnit;
		atlas.addShape(slughorn::Key(i + 1), shapeInfo);
		paints.push_back(ConvertPaint(shape.paint, unitsPerEm, atlas));
		keys.push_back(i + 1);
	}
	atlas.build();
	for (uint32_t i = 0; i < keys.size(); i++)
	{
		std::optional<slughorn::Atlas::Shape> shape = atlas.getShape(slughorn::Key(keys[i]));
		if (shape)
			graphic.shapes.push_back({ *shape, paints[i] });
	}
}

void sf::Renderer::VectorShapes::AppendText(const Text& text, const Font& font, const glm::vec2& anchor, std::vector<Vertex>& vertices)
{
	/* The stroke is centered on the glyph contour and the fill covers its inner half */
	float outlineRadius = glm::clamp(text.outlineWidth, 0.0f, MaxOutlineWidthEm);

	/* A space is a fixed size and each line is as wide as its last glyph's bounds */
	struct PlacedGlyph
	{
		const Glyph* glyph;
		float penX;
		uint32_t line;
	};
	std::vector<PlacedGlyph> placedGlyphs;
	std::vector<float> lineWidths = { 0.0f };
	float letterAdvance = 0.0f;
	float wordAdvance = 0.0f;
	for (const char* character = text.string; *character != '\0'; character++)
	{
		if (*character == ' ')
			wordAdvance += SpaceSizeEm;
		else if (*character == '\t')
			wordAdvance += SpaceSizeEm * 4.0f;
		else if (*character == '\n')
		{
			lineWidths.push_back(0.0f);
			letterAdvance = 0.0f;
			wordAdvance = 0.0f;
		}
		else
		{
			std::unordered_map<uint32_t, Glyph>::const_iterator glyphIt = font.glyphs.find((unsigned char) *character);
			const Glyph* glyph = glyphIt != font.glyphs.end() ? &glyphIt->second : &font.missingGlyph;
			float penX = letterAdvance + wordAdvance;
			placedGlyphs.push_back({ glyph, penX, (uint32_t) lineWidths.size() - 1 });
			float boundsWidth = glyph->maxX - glyph->minX + GlyphBoundsPaddingEm;
			lineWidths.back() = penX + (glyph->minX + glyph->maxX) * 0.5f + boundsWidth;
			letterAdvance += glyph->advance;
		}
	}

	uint32_t lineCount = (uint32_t) lineWidths.size();
	float alignedLine =
		text.alignmentV == Alignment::Center ? LineHeightEm * ((float) lineCount - 2.0f) * 0.5f :
		text.alignmentV == Alignment::Bottom ? LineHeightEm * ((float) lineCount - 1.0f) :
		-LineHeightEm;
	std::vector<glm::vec2> origins;
	origins.reserve(placedGlyphs.size());
	for (const PlacedGlyph& placedGlyph : placedGlyphs)
	{
		float lineWidth = lineWidths[placedGlyph.line] * text.size;
		float alignmentOffset = text.alignmentH == Alignment::Right ? lineWidth : text.alignmentH == Alignment::Center ? lineWidth * 0.5f : 0.0f;
		origins.push_back(glm::vec2(
			anchor.x + placedGlyph.penX * text.size - alignmentOffset,
			anchor.y - (alignedLine - LineHeightEm * (float) placedGlyph.line) * text.size));
	}

	/* Fonts have y going up */
	glm::vec3 emX = glm::vec3(text.size, 0.0f, 0.0f);
	glm::vec3 emY = glm::vec3(0.0f, -text.size, 0.0f);
	vertices.reserve(vertices.size() + placedGlyphs.size() * (outlineRadius > 0.0f ? 12 : 6));
	/* Every outline goes before every fill so outlines don't cover the neighbouring glyphs */
	if (outlineRadius > 0.0f)
	{
		ShapePaint outlinePaint;
		outlinePaint.color = text.outlineColor;
		for (uint32_t i = 0; i < placedGlyphs.size(); i++)
			if (placedGlyphs[i].glyph->hasOutlineShape)
				AppendShape(placedGlyphs[i].glyph->outlineShape, outlinePaint, glm::vec3(origins[i], 0.0f), emX, emY, text.size, outlineRadius, vertices);
	}
	ShapePaint paint;
	paint.color = text.color;
	for (uint32_t i = 0; i < placedGlyphs.size(); i++)
		if (placedGlyphs[i].glyph->hasShape)
			AppendShape(placedGlyphs[i].glyph->shape, paint, glm::vec3(origins[i], 0.0f), emX, emY, text.size, 0.0f, vertices);
}

void sf::Renderer::VectorShapes::AppendGraphic(const Graphic& graphic, const glm::vec2& topLeft, float scale, std::vector<Vertex>& vertices)
{
	vertices.reserve(vertices.size() + graphic.shapes.size() * 6);
	float pixelsPerEm = scale / graphic.emPerUnit;
	glm::vec3 emX = glm::vec3(pixelsPerEm, 0.0f, 0.0f);
	glm::vec3 emY = glm::vec3(0.0f, pixelsPerEm, 0.0f);
	for (const GraphicShape& shape : graphic.shapes)
		AppendShape(shape.shape, shape.paint, glm::vec3(topLeft, 0.0f), emX, emY, pixelsPerEm, shape.shape.strokeRadius, vertices);
}

void sf::Renderer::VectorShapes::AppendGraphicInWorld(const Graphic& graphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down, float pixelsPerUnit,
	std::vector<Vertex>& vertices)
{
	vertices.reserve(vertices.size() + graphic.shapes.size() * 6);
	/* VectorGraphic coordinates have y going down like em */
	glm::vec3 emX = right / graphic.emPerUnit;
	glm::vec3 emY = down / graphic.emPerUnit;
	float pixelsPerEm = pixelsPerUnit / graphic.emPerUnit;
	for (const GraphicShape& shape : graphic.shapes)
		AppendShape(shape.shape, shape.paint, topLeft, emX, emY, pixelsPerEm, shape.shape.strokeRadius, vertices);
}

glm::mat4 sf::Renderer::VectorShapes::PixelsToClip(const glm::vec2& renderTargetSize)
{
	glm::mat4 pixelsToClip(0.0f);
	pixelsToClip[0][0] = 2.0f / renderTargetSize.x;
	pixelsToClip[1][1] = -2.0f / renderTargetSize.y;
	pixelsToClip[3] = glm::vec4(-1.0f, 1.0f, 0.0f, 1.0f);
	return pixelsToClip;
}
