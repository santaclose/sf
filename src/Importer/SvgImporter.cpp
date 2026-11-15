#include "SvgImporter.h"

/* Also compiles the NanoSVG implementation */
#define SLUGHORN_NANOSVG_IMPLEMENTATION
#include <slughorn/nanosvg.hpp>
#include <nanosvgrast.h>

namespace sf::SvgImporter {

	std::vector<NSVGimage*> svgData;

	glm::vec4 UnpackColor(unsigned int abgr, float opacity)
	{
		return glm::vec4(abgr & 0xFF, (abgr >> 8) & 0xFF, (abgr >> 16) & 0xFF, (abgr >> 24) & 0xFF) / 255.0f * glm::vec4(1.0f, 1.0f, 1.0f, opacity);
	}

	bool ConvertPaint(const NSVGpaint& svgPaint, float opacity, const float* bounds, VectorGraphic::Paint& paint)
	{
		if (svgPaint.type == NSVG_PAINT_COLOR)
		{
			paint.type = VectorGraphic::PaintType::Color;
			paint.color = UnpackColor(svgPaint.color, opacity);
			return paint.color.a > 0.0f;
		}
		if (svgPaint.type != NSVG_PAINT_LINEAR_GRADIENT && svgPaint.type != NSVG_PAINT_RADIAL_GRADIENT)
			return false;
		const NSVGgradient* gradient = svgPaint.gradient;
		if (gradient == nullptr || gradient->nstops == 0)
			return false;

		paint.type = svgPaint.type == NSVG_PAINT_LINEAR_GRADIENT ? VectorGraphic::PaintType::LinearGradient : VectorGraphic::PaintType::RadialGradient;
		paint.stops.clear();
		for (int i = 0; i < gradient->nstops; i++)
			paint.stops.push_back({ gradient->stops[i].offset, UnpackColor(gradient->stops[i].color, opacity) });
		/* NanoSVG's xform already maps image coordinates to gradient space */
		const float* xform = gradient->xform;
		paint.gradientTransform = glm::mat3(
			xform[0], xform[1], 0.0f,
			xform[2], xform[3], 0.0f,
			xform[4], xform[5], 1.0f);
		/* NanoSVG sizes radial gradients relative to the bounding box with a single radius,
		scale each axis back to the box like slughorn's own SVG loader */
		float width = bounds[2] - bounds[0];
		float height = bounds[3] - bounds[1];
		if (paint.type == VectorGraphic::PaintType::RadialGradient && gradient->units == NSVG_OBJECT_SPACE && width > 0.0f && height > 0.0f)
		{
			float radius = glm::sqrt(width * width + height * height) / glm::sqrt(2.0f);
			paint.gradientTransform = glm::mat3(
				radius / width, 0.0f, 0.0f,
				0.0f, radius / height, 0.0f,
				0.0f, 0.0f, 1.0f) * paint.gradientTransform;
		}
		return true;
	}

	/* SVG fills close open paths implicitly, the nonzero rule needs every contour closed */
	void CloseContours(std::vector<VectorGraphic::Curve>& curves)
	{
		std::vector<VectorGraphic::Curve> closed;
		closed.reserve(curves.size());
		glm::vec2 contourStart = curves.empty() ? glm::vec2(0.0f) : curves[0].p0;
		for (uint32_t i = 0; i < curves.size(); i++)
		{
			closed.push_back(curves[i]);
			bool contourEnds = i + 1 == curves.size() || curves[i + 1].p0 != curves[i].p2;
			if (!contourEnds)
				continue;
			if (curves[i].p2 != contourStart)
				closed.push_back({ curves[i].p2, contourStart, contourStart });
			if (i + 1 < curves.size())
				contourStart = curves[i + 1].p0;
		}
		curves = std::move(closed);
	}
}

int sf::SvgImporter::Load(const std::string& filePath, const char* units, float dpi)
{
	static std::unordered_map <std::string, int> alreadyImportedCache;
	if (alreadyImportedCache.find(filePath) != alreadyImportedCache.end())
		return alreadyImportedCache[filePath];

	NSVGimage* image = nsvgParseFromFile(filePath.c_str(), units, dpi);
	if (image == nullptr)
	{
		printf("[SvgImporter] Could not read file: %s\n", filePath.c_str());
		return -1;
	}

	int newId = svgData.size();
	alreadyImportedCache[filePath] = newId;

	printf("[SvgImporter] Assigning ID %u to file %s\n", newId, filePath.c_str());
	svgData.push_back(image);
	return newId;
}

void sf::SvgImporter::Destroy(int id)
{
	assert(id > -1 && id < svgData.size());
	assert(svgData[id] != nullptr);
	nsvgDelete(svgData[id]);
	svgData[id] = nullptr;
}

bool sf::SvgImporter::GenerateVectorGraphic(int id, VectorGraphic& vectorGraphic)
{
	assert(id > -1 && id < svgData.size());
	assert(svgData[id] != nullptr);

	NSVGimage* image = svgData[id];
	vectorGraphic.size = glm::vec2(image->width, image->height);
	vectorGraphic.shapes.clear();
	for (NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next)
	{
		if (!(shape->flags & NSVG_FLAGS_VISIBLE))
			continue;

		/* Cubic curves split into quadratics and evenodd fills turned into nonzero, kept in image coordinates */
		std::pair<slughorn::Atlas::ShapeInfo, slughorn::Transform> decomposed = slughorn::nanosvg::decomposePath(shape, 1.0f, {}, false);
		if (decomposed.first.curves.empty())
			continue;
		std::vector<VectorGraphic::Curve> curves;
		curves.reserve(decomposed.first.curves.size());
		for (const slughorn::Atlas::Curve& curve : decomposed.first.curves)
			curves.push_back({ { curve.x1, curve.y1 }, { curve.x2, curve.y2 }, { curve.x3, curve.y3 } });

		/* Same order as nanosvgrast, three 2 bit fields */
		for (uint32_t i = 0; i < 3; i++)
		{
			uint32_t paintOrder = (shape->paintOrder >> (2 * i)) & 0x03;
			VectorGraphic::Shape bezierShape;
			if (paintOrder == NSVG_PAINT_FILL && ConvertPaint(shape->fill, shape->opacity, shape->bounds, bezierShape.paint))
			{
				bezierShape.curves = curves;
				CloseContours(bezierShape.curves);
			}
			else if (paintOrder == NSVG_PAINT_STROKE && shape->strokeWidth > 0.0f && ConvertPaint(shape->stroke, shape->opacity, shape->bounds, bezierShape.paint))
			{
				bezierShape.curves = curves;
				bezierShape.strokeWidth = shape->strokeWidth;
			}
			else
				continue;
			vectorGraphic.shapes.push_back(std::move(bezierShape));
		}
	}
	return true;
}

bool sf::SvgImporter::RenderToBitmap(int id, Bitmap& bitmap, float scale)
{
	assert(id > -1 && id < svgData.size());
	assert(svgData[id] != nullptr);

	NSVGimage* image = svgData[id];
	NSVGrasterizer* rast = NULL;

	int w = (int)(image->width * scale) + 1;
	int h = (int)(image->height * scale) + 1;

	rast = nsvgCreateRasterizer();
	if (rast == NULL)
	{
		printf("[SvgImporter] Could not init rasterizer.\n");
		return false;
	}

	bitmap.Destroy();

	bitmap.dataType = DataType::u8;
	bitmap.channelCount = 4;
	bitmap.width = w;
	bitmap.height = h;
	bitmap.buffer = new uint8_t[w * h * 4];

	nsvgRasterize(rast, image, 0, 0, scale, bitmap.buffer + (h - 1) * w * 4, w, h, -w * 4);

	nsvgDeleteRasterizer(rast);
	return true;
}
