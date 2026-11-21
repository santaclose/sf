#include "NvrhiVector.h"

#include <cstddef>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

#include <slughorn/slughorn.hpp>
#include <stb_truetype.h>

#include <Alignment.h>
#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiShader.h>

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		/* The shader hardcodes the texel row length, see TEX_WIDTH in slug.frag.glsl */
		constexpr uint32_t AtlasTextureWidth = 512;

		/* Same layout constants as sebtext, see TextData.cpp and shader.vert.glsl */
		constexpr float SpaceSizeEm = 0.333f;
		constexpr float LineHeightEm = 1.3f;
		constexpr float GlyphBoundsPaddingEm = 0.005f;
		/* Glyph outlines are baked into the font atlas for this width, wider Text::outlineWidth values are clamped */
		constexpr float MaxOutlineWidthEm = 0.15f;
		constexpr uint8_t OutlineKeyMask = 1;

		enum class PaintType
		{
			Color = 0,
			LinearGradient = 1,
			RadialGradient = 2
		};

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

		struct PushConstants
		{
			glm::mat4 positionToClip;
			float gradientCount;
			float padding[3];
		};

		/* GPU copy of a built slughorn::Atlas */
		struct GpuAtlas
		{
			nvrhi::TextureHandle curveTexture;
			nvrhi::TextureHandle bandTexture;
			nvrhi::TextureHandle gradientTexture;
			nvrhi::BindingSetHandle bindingSet;
			uint32_t gradientCount = 0;
		};

		/* How a shape is painted, the gradient rows map em coordinates to gradient space */
		struct ShapePaint
		{
			glm::vec4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			glm::vec4 gradientX = { 0.0f, 0.0f, 0.0f, 0.0f };
			glm::vec4 gradientY = { 0.0f, 0.0f, 0.0f, (float) PaintType::Color };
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
			bool valid = false;
			bool hasOutlines = false;
			std::unordered_map<uint32_t, Glyph> glyphs; // by codepoint
			Glyph missingGlyph;
			GpuAtlas atlas;
		};

		struct VectorGraphicShape
		{
			slughorn::Atlas::Shape shape;
			ShapePaint paint;
		};

		struct VectorGraphicData
		{
			bool valid = false;
			float emPerUnit = 1.0f; // VectorGraphic coordinates times this are em
			std::vector<VectorGraphicShape> shapes;
			GpuAtlas atlas;
		};

		struct VectorState
		{
			bool failed = false;
			nvrhi::BindingLayoutHandle bindingLayout;
			nvrhi::ShaderHandle vertexShader;
			nvrhi::ShaderHandle fragmentShader;
			nvrhi::InputLayoutHandle inputLayout;
			nvrhi::SamplerHandle gradientSampler;
			nvrhi::TextureHandle emptyGradientTexture;
			std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> pipelines;
			nvrhi::BufferHandle vertexBuffer;
			std::unordered_map<std::string, Font> fonts;
			std::unordered_map<const VectorGraphic*, VectorGraphicData> vectorGraphics;
		};
		VectorState* state = nullptr;

		bool ReadFile(const std::string& filePath, std::string& contents)
		{
			std::ifstream ifs(filePath, std::ios::binary);
			if (ifs.fail())
			{
				std::cout << "[NvrhiVector] Could not read file: " << filePath << std::endl;
				return false;
			}
			contents.assign((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
			return true;
		}

		bool Initialize()
		{
			if (state != nullptr)
				return !state->failed;
			state = new VectorState();
			nvrhi::IDevice* device = GetDevice();

			std::string vertexSource, fragmentSource;
			if (ReadFile("assets/shaders/slug.vert.glsl", vertexSource) && ReadFile("assets/shaders/slug.frag.glsl", fragmentSource))
			{
				state->vertexShader = CreateShader(nvrhi::ShaderType::Vertex, vertexSource, "assets/shaders/slug.vert.glsl");
				state->fragmentShader = CreateShader(nvrhi::ShaderType::Pixel, fragmentSource, "assets/shaders/slug.frag.glsl");
			}
			if (!state->vertexShader || !state->fragmentShader)
			{
				std::cout << "[NvrhiVector] Could not create the slug shaders, text and VectorImages will not be drawn" << std::endl;
				state->failed = true;
				return false;
			}

			/* Locations follow the attribute order */
			const nvrhi::VertexAttributeDesc attributes[] = {
				nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(offsetof(Vertex, position)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("EMCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(Vertex, emCoord)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("COLOR").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, color)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("BANDTRANSFORM").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, bandTransform)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("SHAPEDATA").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, shapeData)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("GRADIENTX").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, gradientX)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("GRADIENTY").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, gradientY)).setElementStride(sizeof(Vertex)),
				nvrhi::VertexAttributeDesc().setName("STROKERADIUS").setFormat(nvrhi::Format::R32_FLOAT).setOffset(offsetof(Vertex, strokeRadius)).setElementStride(sizeof(Vertex))
			};
			state->inputLayout = device->createInputLayout(attributes, (uint32_t) std::size(attributes), state->vertexShader);

			state->bindingLayout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
				.setVisibility(nvrhi::ShaderType::All)
				.setRegisterSpaceAndDescriptorSet(0)
				.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
				.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
				.addItem(nvrhi::BindingLayoutItem::Sampler(3))
				.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PushConstants))));

			state->gradientSampler = device->createSampler(nvrhi::SamplerDesc()
				.setAllFilters(true)
				.setAllAddressModes(nvrhi::SamplerAddressMode::ClampToEdge));

			/* Bound when an atlas has no gradients */
			const uint32_t white = 0xFFFFFFFF;
			state->emptyGradientTexture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(1).setHeight(1)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName("Empty gradient strip"));
			GetCommandList()->writeTexture(state->emptyGradientTexture, 0, 0, &white, sizeof(white));
			return true;
		}

		nvrhi::TextureHandle UploadAtlasTexture(const slughorn::Atlas::TextureData& data, const char* debugName)
		{
			nvrhi::Format format;
			uint32_t texelSize;
			switch (data.format)
			{
			case slughorn::Atlas::TextureData::Format::RGBA32F: format = nvrhi::Format::RGBA32_FLOAT; texelSize = 16; break;
			case slughorn::Atlas::TextureData::Format::RGBA16F: format = nvrhi::Format::RGBA16_FLOAT; texelSize = 8; break;
			case slughorn::Atlas::TextureData::Format::RG16UI: format = nvrhi::Format::RG16_UINT; texelSize = 4; break;
			case slughorn::Atlas::TextureData::Format::RGBA16UI: format = nvrhi::Format::RGBA16_UINT; texelSize = 8; break;
			case slughorn::Atlas::TextureData::Format::RGBA8: format = nvrhi::Format::RGBA8_UNORM; texelSize = 4; break;
			default:
				std::cout << "[NvrhiVector] Unsupported atlas texture format for " << debugName << std::endl;
				return nullptr;
			}
			if (data.empty() || data.width == 0 || data.height == 0)
				return nullptr;
			nvrhi::TextureHandle texture = GetDevice()->createTexture(nvrhi::TextureDesc()
				.setWidth(data.width).setHeight(data.height)
				.setFormat(format)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName(debugName));
			GetCommandList()->writeTexture(texture, 0, 0, data.bytes.data(), data.width * texelSize);
			return texture;
		}

		bool CreateGpuAtlas(const slughorn::Atlas& atlas, GpuAtlas& gpuAtlas)
		{
			if (atlas.getTextureWidth() != AtlasTextureWidth)
			{
				std::cout << "[NvrhiVector] Atlas texture width must be " << AtlasTextureWidth << std::endl;
				return false;
			}
			gpuAtlas.curveTexture = UploadAtlasTexture(atlas.getCurveTextureData(), "Slug curves");
			gpuAtlas.bandTexture = UploadAtlasTexture(atlas.getBandTextureData(), "Slug bands");
			if (!gpuAtlas.curveTexture || !gpuAtlas.bandTexture)
				return false;
			gpuAtlas.gradientTexture = UploadAtlasTexture(atlas.getGradientTextureData(), "Slug gradients");
			gpuAtlas.gradientCount = gpuAtlas.gradientTexture ? atlas.getGradientTextureData().height : 1;
			if (!gpuAtlas.gradientTexture)
				gpuAtlas.gradientTexture = state->emptyGradientTexture;
			gpuAtlas.bindingSet = GetDevice()->createBindingSet(nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, gpuAtlas.curveTexture))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(1, gpuAtlas.bandTexture))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(2, gpuAtlas.gradientTexture))
				.addItem(nvrhi::BindingSetItem::Sampler(3, state->gradientSampler))
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(PushConstants))), state->bindingLayout);
			return true;
		}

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

		/* The first outlined text using a font rebuilds its atlas with the outline shapes */
		Font* GetFont(const char* fontPath, bool withOutlines)
		{
			std::unordered_map<std::string, Font>::iterator it = state->fonts.find(fontPath);
			if (it != state->fonts.end() && (!it->second.valid || !withOutlines || it->second.hasOutlines))
				return it->second.valid ? &it->second : nullptr;
			Font& font = state->fonts[fontPath];
			font = Font();

			std::string ttf;
			stbtt_fontinfo fontInfo;
			if (!ReadFile(fontPath, ttf) ||
				!stbtt_InitFont(&fontInfo, (const unsigned char*) ttf.data(), stbtt_GetFontOffsetForIndex((const unsigned char*) ttf.data(), 0)))
			{
				std::cout << "[NvrhiVector] Could not load font: " << fontPath << std::endl;
				return nullptr;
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

			slughorn::Atlas atlas(AtlasTextureWidth);
			std::unordered_map<int, bool> glyphHasShape;
			for (const std::pair<uint32_t, int>& codepointGlyph : codepointGlyphs)
				if (glyphHasShape.find(codepointGlyph.second) == glyphHasShape.end())
					glyphHasShape[codepointGlyph.second] = AddGlyphShape(fontInfo, codepointGlyph.second, emPerUnit, withOutlines ? MaxOutlineWidthEm : 0.0f, atlas);
			atlas.build();
			if (!CreateGpuAtlas(atlas, font.atlas))
				return nullptr;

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
			font.valid = true;
			font.hasOutlines = withOutlines;
			printf("[NvrhiVector] Loaded font %s with %u glyphs\n", fontPath, (uint32_t) font.glyphs.size());
			return &font;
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

		VectorGraphicData* GetVectorGraphicData(const VectorGraphic& vectorGraphic)
		{
			std::unordered_map<const VectorGraphic*, VectorGraphicData>::iterator it = state->vectorGraphics.find(&vectorGraphic);
			if (it != state->vectorGraphics.end())
				return it->second.valid ? &it->second : nullptr;
			VectorGraphicData& data = state->vectorGraphics[&vectorGraphic];

			/* Normalized to the width like slughorn's own SVG loader */
			float unitsPerEm = glm::max(vectorGraphic.size.x, 1e-6f);
			data.emPerUnit = 1.0f / unitsPerEm;
			slughorn::Atlas atlas(AtlasTextureWidth);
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
						{ curve.p0.x * data.emPerUnit, curve.p0.y * data.emPerUnit },
						{ curve.p1.x * data.emPerUnit, curve.p1.y * data.emPerUnit },
						{ curve.p2.x * data.emPerUnit, curve.p2.y * data.emPerUnit }));
				shapeInfo.strokeRadius = shape.strokeWidth * 0.5f * data.emPerUnit;
				atlas.addShape(slughorn::Key(i + 1), shapeInfo);
				paints.push_back(ConvertPaint(shape.paint, unitsPerEm, atlas));
				keys.push_back(i + 1);
			}
			atlas.build();
			if (!CreateGpuAtlas(atlas, data.atlas))
				return nullptr;
			for (uint32_t i = 0; i < keys.size(); i++)
			{
				std::optional<slughorn::Atlas::Shape> shape = atlas.getShape(slughorn::Key(keys[i]));
				if (shape)
					data.shapes.push_back({ *shape, paints[i] });
			}
			data.valid = true;
			return &data;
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

		/* depthTest hides the shapes behind closer geometry without writing depth, like the other transparent draws */
		nvrhi::IGraphicsPipeline* GetPipeline(nvrhi::IFramebuffer* framebuffer, bool depthTest, NvrhiStencilMode stencilMode)
		{
			const nvrhi::FramebufferInfoEx& framebufferInfo = framebuffer->getFramebufferInfo();
			bool hasDepth = framebufferInfo.depthFormat != nvrhi::Format::UNKNOWN;
			depthTest = depthTest && hasDepth;
			bool skipMasked = hasDepth && stencilMode == NvrhiStencilMode::SkipMasked;
			uint64_t key = ((uint64_t) framebufferInfo.colorFormats[0] << 40) | ((uint64_t) framebufferInfo.depthFormat << 24) |
				((uint64_t) skipMasked << 17) | ((uint64_t) depthTest << 16) | framebufferInfo.sampleCount;
			nvrhi::GraphicsPipelineHandle& pipeline = state->pipelines[key];
			if (pipeline)
				return pipeline;

			nvrhi::RenderState renderState;
			renderState.rasterState.setCullNone();
			renderState.depthStencilState.setDepthTestEnable(depthTest).setDepthWriteEnable(false)
				.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual).setStencilEnable(skipMasked);
			/* Same stencil test as NvrhiMaterial, only draws where the render targets inside this one are not */
			if (skipMasked)
				renderState.depthStencilState.setStencilRefValue(0).setStencilWriteMask(0)
					.setFrontFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal))
					.setBackFaceStencil(nvrhi::DepthStencilState::StencilOpDesc().setStencilFunc(nvrhi::ComparisonFunc::Equal));
			/* Same blending as the OpenGL text and sprites */
			renderState.blendState.targets[0].setBlendEnable(true)
				.setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One);
			pipeline = GetDevice()->createGraphicsPipeline(nvrhi::GraphicsPipelineDesc()
				.setVertexShader(state->vertexShader)
				.setPixelShader(state->fragmentShader)
				.setInputLayout(state->inputLayout)
				.setPrimType(nvrhi::PrimitiveType::TriangleList)
				.setRenderState(renderState)
				.addBindingLayout(state->bindingLayout), framebufferInfo);
			return pipeline;
		}

		/* Maps render target pixels with y going down to clip space */
		glm::mat4 PixelsToClip(const glm::vec2& renderTargetSize)
		{
			glm::mat4 pixelsToClip(0.0f);
			pixelsToClip[0][0] = 2.0f / renderTargetSize.x;
			pixelsToClip[1][1] = -2.0f / renderTargetSize.y;
			pixelsToClip[3] = glm::vec4(-1.0f, 1.0f, 0.0f, 1.0f);
			return pixelsToClip;
		}

		void Draw(const GpuAtlas& atlas, const std::vector<Vertex>& vertices, const VectorTarget& target, const glm::mat4& positionToClip,
			bool depthTest = false, NvrhiStencilMode stencilMode = NvrhiStencilMode::None)
		{
			if (vertices.empty())
				return;
			nvrhi::IGraphicsPipeline* pipeline = GetPipeline(target.framebuffer, depthTest, stencilMode);
			if (pipeline == nullptr)
				return;
			nvrhi::ICommandList* commandList = GetCommandList();
			size_t byteSize = vertices.size() * sizeof(Vertex);
			if (!state->vertexBuffer || state->vertexBuffer->getDesc().byteSize < byteSize)
			{
				size_t capacity = 64 * sizeof(Vertex);
				while (capacity < byteSize)
					capacity *= 2;
				state->vertexBuffer = GetDevice()->createBuffer(nvrhi::BufferDesc()
					.setByteSize(capacity)
					.setIsVertexBuffer(true)
					.setInitialState(nvrhi::ResourceStates::VertexBuffer)
					.setKeepInitialState(true)
					.setDebugName("Slug vertices"));
			}
			commandList->writeBuffer(state->vertexBuffer, vertices.data(), byteSize);

			nvrhi::GraphicsState graphicsState;
			graphicsState.pipeline = pipeline;
			graphicsState.framebuffer = target.framebuffer;
			graphicsState.viewport.addViewportAndScissorRect(target.viewport);
			graphicsState.bindings = { atlas.bindingSet };
			graphicsState.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(state->vertexBuffer).setSlot(0).setOffset(0) };
			commandList->setGraphicsState(graphicsState);
			PushConstants pushConstants = { positionToClip, (float) atlas.gradientCount, { 0.0f, 0.0f, 0.0f } };
			commandList->setPushConstants(&pushConstants, sizeof(pushConstants));
			commandList->draw(nvrhi::DrawArguments().setVertexCount((uint32_t) vertices.size()));
		}
	}
}

void sf::Renderer::Nvrhi::DrawVectorText(const Text& text, const glm::vec2& anchor, const VectorTarget& target)
{
	if (text.fontPath == nullptr || text.string == nullptr || !Initialize())
		return;
	/* The stroke is centered on the glyph contour and the fill covers its inner half */
	float outlineRadius = glm::clamp(text.outlineWidth, 0.0f, MaxOutlineWidthEm);
	Font* font = GetFont(text.fontPath, outlineRadius > 0.0f);
	if (font == nullptr)
		return;

	/* Same layout as sebtext, a space is a fixed size and each line is as wide as its last glyph's bounds */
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
			std::unordered_map<uint32_t, Glyph>::const_iterator glyphIt = font->glyphs.find((unsigned char) *character);
			const Glyph* glyph = glyphIt != font->glyphs.end() ? &glyphIt->second : &font->missingGlyph;
			float penX = letterAdvance + wordAdvance;
			placedGlyphs.push_back({ glyph, penX, (uint32_t) lineWidths.size() - 1 });
			float boundsWidth = glyph->maxX - glyph->minX + GlyphBoundsPaddingEm;
			lineWidths.back() = penX + (glyph->minX + glyph->maxX) * 0.5f + boundsWidth;
			letterAdvance += glyph->advance;
		}
	}

	uint32_t lineCount = (uint32_t) lineWidths.size();
	float alignedLine =
		text.alignmentV == ALIGNMENT_CENTER ? LineHeightEm * ((float) lineCount - 2.0f) * 0.5f :
		text.alignmentV == ALIGNMENT_BOTTOM ? LineHeightEm * ((float) lineCount - 1.0f) :
		-LineHeightEm;
	std::vector<glm::vec2> origins;
	origins.reserve(placedGlyphs.size());
	for (const PlacedGlyph& placedGlyph : placedGlyphs)
	{
		float lineWidth = lineWidths[placedGlyph.line] * text.size;
		float alignmentOffset = text.alignmentH == ALIGNMENT_RIGHT ? lineWidth : text.alignmentH == ALIGNMENT_CENTER ? lineWidth * 0.5f : 0.0f;
		origins.push_back(glm::vec2(
			anchor.x + placedGlyph.penX * text.size - alignmentOffset,
			anchor.y - (alignedLine - LineHeightEm * (float) placedGlyph.line) * text.size));
	}

	/* Fonts have y going up */
	glm::vec3 emX = glm::vec3(text.size, 0.0f, 0.0f);
	glm::vec3 emY = glm::vec3(0.0f, -text.size, 0.0f);
	std::vector<Vertex> vertices;
	vertices.reserve(placedGlyphs.size() * (outlineRadius > 0.0f ? 12 : 6));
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
	Draw(font->atlas, vertices, target, PixelsToClip(target.size));
}

void sf::Renderer::Nvrhi::DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const VectorTarget& target)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	vertices.reserve(data->shapes.size() * 6);
	float pixelsPerEm = scale / data->emPerUnit;
	glm::vec3 emX = glm::vec3(pixelsPerEm, 0.0f, 0.0f);
	glm::vec3 emY = glm::vec3(0.0f, pixelsPerEm, 0.0f);
	for (const VectorGraphicShape& shape : data->shapes)
		AppendShape(shape.shape, shape.paint, glm::vec3(topLeft, 0.0f), emX, emY, pixelsPerEm, shape.shape.strokeRadius, vertices);
	Draw(data->atlas, vertices, target, PixelsToClip(target.size));
}

void sf::Renderer::Nvrhi::DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
	float pixelsPerUnit, const glm::mat4& worldToClip, NvrhiStencilMode stencilMode, const VectorTarget& target)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	vertices.reserve(data->shapes.size() * 6);
	/* VectorGraphic coordinates have y going down like em */
	glm::vec3 emX = right / data->emPerUnit;
	glm::vec3 emY = down / data->emPerUnit;
	float pixelsPerEm = pixelsPerUnit / data->emPerUnit;
	for (const VectorGraphicShape& shape : data->shapes)
		AppendShape(shape.shape, shape.paint, topLeft, emX, emY, pixelsPerEm, shape.shape.strokeRadius, vertices);
	Draw(data->atlas, vertices, target, worldToClip, true, stencilMode);
}

void sf::Renderer::Nvrhi::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	if (state != nullptr)
		state->vectorGraphics.erase(&vectorGraphic);
}

void sf::Renderer::Nvrhi::TerminateVector()
{
	delete state;
	state = nullptr;
}