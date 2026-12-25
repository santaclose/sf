#pragma once

#include <string>
#include <unordered_set>
#include <unordered_map>
#include <cstdint>

#include <BufferLayout.h>
#include <Bitmap.h>

namespace sf
{
	union UniformData
	{
		const void* p;
		float f32;
		int32_t i32;
		uint32_t u32;
	};

	struct Uniform
	{
		DataType dataType;
		UniformData data;
	};

	struct MaterialBuffer
	{
		const char* name;
		uint8_t* pointer;
		Buffer::Layout layout;
		uint32_t size;
		DataType dataType;
	};

	enum class RendererUniformData
	{
		IrradianceMap = 0,
		PrefilterMap = 1,
		BrdfLUT = 2
	};
	struct RendererUniform
	{
		DataType dataType;
		RendererUniformData data;
	};
	enum class MaterialBlendMode
	{
		None, Alpha, Multiply, Add
	};
	enum class MaterialDrawMode
	{
		Fill, Lines
	};

	struct Material
	{
		/* The fragment shader can define void ImpostorBake() and void ImpostorDraw(), and call them in that order from main.
		Impostors bake only the first, and run the second when they're drawn, usually for what depends on where an instance is.
		Without them, or if the pieces of the mesh have different materials, everything is baked. OUT_COLOR has the baked color
		when ImpostorDraw starts, and fWorldPos is the only input it can use, the others are undefined on an impostor */
		std::string vertShaderFilePath, fragShaderFilePath, tescShaderFilePath, teseShaderFilePath;
		std::string taskShaderFilePath, meshShaderFilePath;

		std::unordered_map<std::string, Uniform> uniforms;
		std::unordered_map<std::string, RendererUniform> rendererUniforms;
		std::vector<MaterialBuffer> buffers;
		bool isDoubleSided = false;
		bool usesAlphaToCoverage = false;
		MaterialDrawMode drawMode = MaterialDrawMode::Fill;
		MaterialBlendMode blendMode = MaterialBlendMode::None;
		uint32_t tessPatchVertexCount;
		std::string tessSpacing;
		std::string tessWinding;
		uint32_t meshWorkGroupCount;
		void* updateFunction;
	private:
		std::unordered_set<Bitmap*> allocatedBitmaps;
	public:
		Material() = default;
		void CreateFromFile(const std::string& filePath);
		inline bool UsesTessellation() const { return tescShaderFilePath.length() > 0; }
		inline bool UsesMeshShader() const { return meshShaderFilePath.length() > 0; }
		inline bool UsesTaskShader() const { return taskShaderFilePath.length() > 0; }
		~Material();
	};
}