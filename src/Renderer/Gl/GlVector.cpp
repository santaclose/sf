#include "GlVector.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include <glad/glad.h>

#include <Renderer/VectorShapes.h>

namespace sf::GlVector
{
	namespace
	{
		using Renderer::VectorShapes::Vertex;
		using Renderer::VectorShapes::AtlasTextureWidth;

		/* GPU copy of a built slughorn::Atlas */
		struct GlAtlas
		{
			uint32_t gl_curveTexture = 0;
			uint32_t gl_bandTexture = 0;
			uint32_t gl_gradientTexture = 0; // the shared empty strip when the atlas has no gradients
			uint32_t gradientCount = 0;
		};

		struct Font
		{
			bool valid = false;
			bool hasOutlines = false;
			Renderer::VectorShapes::Font shapes;
			GlAtlas atlas;
		};

		struct VectorGraphicData
		{
			bool valid = false;
			Renderer::VectorShapes::Graphic graphic;
			GlAtlas atlas;
		};

		struct VectorState
		{
			bool failed = false;
			uint32_t gl_program = 0;
			int positionToClipLocation = -1;
			int gradientCountLocation = -1;
			uint32_t gl_vao = 0;
			uint32_t gl_vertexBuffer = 0;
			size_t vertexBufferSize = 0;
			uint32_t gl_emptyGradientTexture = 0;
			std::unordered_map<std::string, Font> fonts;
			std::unordered_map<const VectorGraphic*, VectorGraphicData> vectorGraphics;
		};
		VectorState* state = nullptr;

		uint32_t CompileShader(uint32_t type, const std::string& source, const char* filePath)
		{
			uint32_t id = glCreateShader(type);
			const char* src = source.c_str();
			glShaderSource(id, 1, &src, nullptr);
			glCompileShader(id);
			int result;
			glGetShaderiv(id, GL_COMPILE_STATUS, &result);
			if (result == GL_FALSE)
			{
				int length;
				glGetShaderiv(id, GL_INFO_LOG_LENGTH, &length);
				std::string message(length, '\0');
				glGetShaderInfoLog(id, length, &length, message.data());
				std::cout << "[GlVector] Failed to compile " << filePath << std::endl << message << std::endl;
				glDeleteShader(id);
				return 0;
			}
			return id;
		}

		bool CreateProgram()
		{
			std::string vertexSource, fragmentSource;
			if (!Renderer::VectorShapes::ReadFile("assets/shaders/slug.vert.glsl", vertexSource) ||
				!Renderer::VectorShapes::ReadFile("assets/shaders/slug.frag.glsl", fragmentSource))
				return false;
			uint32_t vs = CompileShader(GL_VERTEX_SHADER, vertexSource, "assets/shaders/slug.vert.glsl");
			uint32_t fs = CompileShader(GL_FRAGMENT_SHADER, fragmentSource, "assets/shaders/slug.frag.glsl");
			if (vs != 0 && fs != 0)
			{
				state->gl_program = glCreateProgram();
				glAttachShader(state->gl_program, vs);
				glAttachShader(state->gl_program, fs);
				glLinkProgram(state->gl_program);
			}
			glDeleteShader(vs);
			glDeleteShader(fs);
			if (state->gl_program == 0)
				return false;
			int result;
			glGetProgramiv(state->gl_program, GL_LINK_STATUS, &result);
			if (result == GL_FALSE)
			{
				int length;
				glGetProgramiv(state->gl_program, GL_INFO_LOG_LENGTH, &length);
				std::string message(length, '\0');
				glGetProgramInfoLog(state->gl_program, length, &length, message.data());
				std::cout << "[GlVector] Failed to link the slug shaders" << std::endl << message << std::endl;
				return false;
			}
			state->positionToClipLocation = glGetUniformLocation(state->gl_program, "positionToClip");
			state->gradientCountLocation = glGetUniformLocation(state->gl_program, "gradientCount");
			return true;
		}

		bool Initialize()
		{
			if (state != nullptr)
				return !state->failed;
			state = new VectorState();
			if (!CreateProgram())
			{
				std::cout << "[GlVector] Could not create the slug shaders, text and vector graphics will not be drawn" << std::endl;
				state->failed = true;
				return false;
			}

			glGenVertexArrays(1, &state->gl_vao);
			glGenBuffers(1, &state->gl_vertexBuffer);
			glBindVertexArray(state->gl_vao);
			glBindBuffer(GL_ARRAY_BUFFER, state->gl_vertexBuffer);
			/* Locations follow the attribute order */
			const std::pair<int, size_t> attributes[] = {
				{ 3, offsetof(Vertex, position) },
				{ 2, offsetof(Vertex, emCoord) },
				{ 4, offsetof(Vertex, color) },
				{ 4, offsetof(Vertex, bandTransform) },
				{ 4, offsetof(Vertex, shapeData) },
				{ 4, offsetof(Vertex, gradientX) },
				{ 4, offsetof(Vertex, gradientY) },
				{ 1, offsetof(Vertex, strokeRadius) }
			};
			for (uint32_t i = 0; i < std::size(attributes); i++)
			{
				glEnableVertexAttribArray(i);
				glVertexAttribPointer(i, attributes[i].first, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*) attributes[i].second);
			}
			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);

			/* Bound when an atlas has no gradients */
			const uint32_t white = 0xFFFFFFFF;
			glGenTextures(1, &state->gl_emptyGradientTexture);
			glBindTexture(GL_TEXTURE_2D, state->gl_emptyGradientTexture);
			glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &white);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			return true;
		}

		/* Every texture has one level, integer textures are only complete with nearest filtering */
		uint32_t UploadAtlasTexture(const slughorn::Atlas::TextureData& data, bool linear, const char* name)
		{
			uint32_t internalFormat, format, type;
			switch (data.format)
			{
			case slughorn::Atlas::TextureData::Format::RGBA32F: internalFormat = GL_RGBA32F; format = GL_RGBA; type = GL_FLOAT; break;
			case slughorn::Atlas::TextureData::Format::RGBA16F: internalFormat = GL_RGBA16F; format = GL_RGBA; type = GL_HALF_FLOAT; break;
			case slughorn::Atlas::TextureData::Format::RG16UI: internalFormat = GL_RG16UI; format = GL_RG_INTEGER; type = GL_UNSIGNED_SHORT; linear = false; break;
			case slughorn::Atlas::TextureData::Format::RGBA16UI: internalFormat = GL_RGBA16UI; format = GL_RGBA_INTEGER; type = GL_UNSIGNED_SHORT; linear = false; break;
			case slughorn::Atlas::TextureData::Format::RGBA8: internalFormat = GL_RGBA8; format = GL_RGBA; type = GL_UNSIGNED_BYTE; break;
			default:
				std::cout << "[GlVector] Unsupported atlas texture format for " << name << std::endl;
				return 0;
			}
			if (data.empty() || data.width == 0 || data.height == 0)
				return 0;
			uint32_t texture;
			glGenTextures(1, &texture);
			glBindTexture(GL_TEXTURE_2D, texture);
			glTexStorage2D(GL_TEXTURE_2D, 1, internalFormat, data.width, data.height);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, data.width, data.height, format, type, data.bytes.data());
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			return texture;
		}

		void DeleteGlAtlas(GlAtlas& atlas)
		{
			glDeleteTextures(1, &atlas.gl_curveTexture);
			glDeleteTextures(1, &atlas.gl_bandTexture);
			if (atlas.gl_gradientTexture != state->gl_emptyGradientTexture)
				glDeleteTextures(1, &atlas.gl_gradientTexture);
			atlas = GlAtlas();
		}

		bool CreateGlAtlas(const slughorn::Atlas& atlas, GlAtlas& glAtlas)
		{
			if (atlas.getTextureWidth() != AtlasTextureWidth)
			{
				std::cout << "[GlVector] Atlas texture width must be " << AtlasTextureWidth << std::endl;
				return false;
			}
			glAtlas.gl_curveTexture = UploadAtlasTexture(atlas.getCurveTextureData(), false, "slug curves");
			glAtlas.gl_bandTexture = UploadAtlasTexture(atlas.getBandTextureData(), false, "slug bands");
			glAtlas.gl_gradientTexture = UploadAtlasTexture(atlas.getGradientTextureData(), true, "slug gradients");
			glAtlas.gradientCount = glAtlas.gl_gradientTexture != 0 ? atlas.getGradientTextureData().height : 1;
			if (glAtlas.gl_gradientTexture == 0)
				glAtlas.gl_gradientTexture = state->gl_emptyGradientTexture;
			if (glAtlas.gl_curveTexture == 0 || glAtlas.gl_bandTexture == 0)
			{
				DeleteGlAtlas(glAtlas);
				return false;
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
			DeleteGlAtlas(font.atlas);
			font = Font();
			slughorn::Atlas atlas(AtlasTextureWidth);
			if (!Renderer::VectorShapes::BuildFont(fontPath, withOutlines, atlas, font.shapes) || !CreateGlAtlas(atlas, font.atlas))
				return nullptr;
			font.valid = true;
			font.hasOutlines = withOutlines;
			return &font;
		}

		VectorGraphicData* GetVectorGraphicData(const VectorGraphic& vectorGraphic)
		{
			std::unordered_map<const VectorGraphic*, VectorGraphicData>::iterator it = state->vectorGraphics.find(&vectorGraphic);
			if (it != state->vectorGraphics.end())
				return it->second.valid ? &it->second : nullptr;
			VectorGraphicData& data = state->vectorGraphics[&vectorGraphic];
			slughorn::Atlas atlas(AtlasTextureWidth);
			Renderer::VectorShapes::BuildGraphic(vectorGraphic, atlas, data.graphic);
			if (!CreateGlAtlas(atlas, data.atlas))
				return nullptr;
			data.valid = true;
			return &data;
		}

		/* Blends like the other transparent draws. Screen space draws go on top, depthTest hides the shapes behind
		closer geometry without writing depth */
		void Draw(const GlAtlas& atlas, const std::vector<Vertex>& vertices, const glm::mat4& positionToClip, bool depthTest = false)
		{
			if (vertices.empty())
				return;
			size_t byteSize = vertices.size() * sizeof(Vertex);
			glBindVertexArray(state->gl_vao);
			glBindBuffer(GL_ARRAY_BUFFER, state->gl_vertexBuffer);
			if (state->vertexBufferSize < byteSize)
			{
				size_t capacity = 64 * sizeof(Vertex);
				while (capacity < byteSize)
					capacity *= 2;
				glBufferData(GL_ARRAY_BUFFER, capacity, nullptr, GL_DYNAMIC_DRAW);
				state->vertexBufferSize = capacity;
			}
			glBufferSubData(GL_ARRAY_BUFFER, 0, byteSize, vertices.data());

			if (depthTest)
			{
				glEnable(GL_DEPTH_TEST);
				glDepthFunc(GL_LEQUAL);
				glDepthMask(GL_FALSE);
			}
			else
				glDisable(GL_DEPTH_TEST);
			glDisable(GL_CULL_FACE);
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
			glEnable(GL_BLEND);
			glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
			glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

			glUseProgram(state->gl_program);
			glUniformMatrix4fv(state->positionToClipLocation, 1, GL_FALSE, &positionToClip[0][0]);
			glUniform1f(state->gradientCountLocation, (float) atlas.gradientCount);
			glBindTextureUnit(0, atlas.gl_curveTexture);
			glBindTextureUnit(1, atlas.gl_bandTexture);
			glBindTextureUnit(2, atlas.gl_gradientTexture);
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei) vertices.size());

			if (depthTest)
			{
				glDepthFunc(GL_LESS);
				glDepthMask(GL_TRUE);
			}

			glBindVertexArray(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		}
	}
}

void sf::GlVector::DrawText(const Text& text, const glm::vec2& anchor, const glm::vec2& renderTargetSize)
{
	if (text.fontPath == nullptr || text.string == nullptr || !Initialize())
		return;
	Font* font = GetFont(text.fontPath, text.outlineWidth > 0.0f);
	if (font == nullptr)
		return;
	std::vector<Vertex> vertices;
	Renderer::VectorShapes::AppendText(text, font->shapes, anchor, vertices);
	Draw(font->atlas, vertices, Renderer::VectorShapes::PixelsToClip(renderTargetSize));
}

void sf::GlVector::DrawGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const glm::vec2& renderTargetSize)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	Renderer::VectorShapes::AppendGraphic(data->graphic, topLeft, scale, vertices);
	Draw(data->atlas, vertices, Renderer::VectorShapes::PixelsToClip(renderTargetSize));
}

void sf::GlVector::DrawGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
	float pixelsPerUnit, const glm::mat4& worldToClip)
{
	if (!Initialize())
		return;
	VectorGraphicData* data = GetVectorGraphicData(vectorGraphic);
	if (data == nullptr)
		return;
	std::vector<Vertex> vertices;
	Renderer::VectorShapes::AppendGraphicInWorld(data->graphic, topLeft, right, down, pixelsPerUnit, vertices);
	Draw(data->atlas, vertices, worldToClip, true);
}

void sf::GlVector::InvalidateGraphic(const VectorGraphic& vectorGraphic)
{
	if (state == nullptr)
		return;
	std::unordered_map<const VectorGraphic*, VectorGraphicData>::iterator it = state->vectorGraphics.find(&vectorGraphic);
	if (it == state->vectorGraphics.end())
		return;
	DeleteGlAtlas(it->second.atlas);
	state->vectorGraphics.erase(it);
}

void sf::GlVector::Terminate()
{
	if (state == nullptr)
		return;
	for (std::pair<const std::string, Font>& pair : state->fonts)
		DeleteGlAtlas(pair.second.atlas);
	for (std::pair<const VectorGraphic* const, VectorGraphicData>& pair : state->vectorGraphics)
		DeleteGlAtlas(pair.second.atlas);
	glDeleteTextures(1, &state->gl_emptyGradientTexture);
	glDeleteBuffers(1, &state->gl_vertexBuffer);
	glDeleteVertexArrays(1, &state->gl_vao);
	glDeleteProgram(state->gl_program);
	delete state;
	state = nullptr;
}
