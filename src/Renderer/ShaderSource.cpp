#include "ShaderSource.h"

#include <iostream>
#include <string>
#include <fstream>
#include <cassert>
#include <cstring>
#include <regex>

namespace sf::ShaderSource
{
	void ResolveIncludes(std::string& shaderSource)
	{
		for (int i = 0; i < shaderSource.length(); i++)
		{
			if (strncmp(shaderSource.data() + i, "\n#include <", 11) == 0)
			{
				int j = i + 11;
				for (; shaderSource[j] != '>'; j++);
				std::string filePath = shaderSource.substr(i + 11, j - (i + 11));
				std::ifstream ifs(filePath);
				if (ifs.fail())
					std::cout << "[ShaderSource] Could not read shader include file: " << filePath << std::endl;
				std::string includeText((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
				shaderSource = shaderSource.substr(0, i + 1) + "\n// INCLUDE BEGIN (" + filePath + ")\n" + includeText + "\n// INCLUDE END (" + filePath + ")\n" + shaderSource.substr(j + 1);
			}
		}
	}

	std::string GenerateVertexAttributeShaderHeader(sf::Buffer::Layout vertexBufferLayout, bool isVertexShader)
	{
		uint32_t currentLocation = 0;
		std::string out = "";

		const sf::Buffer::LayoutInfo& layout = vertexBufferLayout.GetInfo();
		for (const auto& [component, componentInfo] : layout.components)
		{
			if (isVertexShader)
			{
				out += "layout(location = " + std::to_string(currentLocation) + ") in ";
				switch (componentInfo.dataType)
				{
					case sf::DataType::f32:
						out += "float"; break;
					case sf::DataType::vec2f32:
						out += "vec2"; break;
					case sf::DataType::vec3f32:
						out += "vec3"; break;
					case sf::DataType::vec4f32:
						out += "vec4"; break;
					case sf::DataType::vec4u16:
						out += "uvec4"; break;
					default:
						assert(!"Missing type, should add to this switch");
				}
				out += " ";
			}
			switch (component)
			{
				case sf::Buffer::Component::Position:
					out += (isVertexShader ? "VA_Position;\n#define HAS_VA_Position 1\n" : "#define HAS_VA_Position 1\n"); break;
				case sf::Buffer::Component::Normal:
					out += (isVertexShader ? "VA_Normal;\n#define HAS_VA_Normal 1\n" : "#define HAS_VA_Normal 1\n"); break;
				case sf::Buffer::Component::Tangent:
					out += (isVertexShader ? "VA_Tangent;\n#define HAS_VA_Tangent 1\n" : "#define HAS_VA_Tangent 1\n"); break;
				case sf::Buffer::Component::Color:
					out += (isVertexShader ? "VA_Color;\n#define HAS_VA_Color 1\n" : "#define HAS_VA_Color 1\n"); break;
				case sf::Buffer::Component::UV:
					out += (isVertexShader ? "VA_UV;\n#define HAS_VA_UV 1\n" : "#define HAS_VA_UV 1\n"); break;
				case sf::Buffer::Component::AO:
					out += (isVertexShader ? "VA_AO;\n#define HAS_VA_AO 1\n" : "#define HAS_VA_AO 1\n"); break;
				case sf::Buffer::Component::BoneWeights:
					out += (isVertexShader ? "VA_BoneWeights;\n#define HAS_VA_BoneWeights 1\n" : "#define HAS_VA_BoneWeights 1\n"); break;
				case sf::Buffer::Component::BoneIndices:
					out += (isVertexShader ? "VA_BoneIndices;\n#define HAS_VA_BoneIndices 1\n" : "#define HAS_VA_BoneIndices 1\n"); break;
			}
			currentLocation++;
		}
		return out;
	}

	static std::string GenerateBufferDeclaration(const sf::MaterialBuffer& mb, uint32_t binding, int descriptorSet)
	{
		std::string out = "";
		out += "layout (std430, " + (descriptorSet >= 0 ? "set = " + std::to_string(descriptorSet) + ", " : std::string()) + "binding = " + std::to_string(binding) + ") buffer _" + std::string(mb.name) + "\n";
		out += "{\n\t";
		switch (mb.dataType)
		{
		case sf::DataType::f32:
			out += "float";
			break;
		case sf::DataType::u32:
			out += "uint";
			break;
		case sf::DataType::i32:
			out += "int";
			break;
		default:
			assert(!"Invalid type for buffer");
			break;
		}
		out += " " + std::string(mb.name) + "[];\n";
		out += "};\n";

		if (mb.layout == 0u)
			return out;

		const sf::Buffer::LayoutInfo& layout =  mb.layout.GetInfo();
		for (const auto& [component, componentInfo] : layout.components)
		{
			/* Only 4 byte element buffers are supported */
			uint32_t stride = layout.GetSize() / 4u;
			uint32_t baseOffset = componentInfo.byteOffset / 4u;
			switch (component)
			{
			case sf::Buffer::Component::Position:
				out += "#define " + std::string(mb.name) + "_LOAD_POSITION vec3(" +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 0) + "], " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 1) + "], " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 2) + "])\n";
				break;
			case sf::Buffer::Component::Rotation:
				out += "#define " + std::string(mb.name) + "_LOAD_ROTATION vec4(" +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 0) + "], " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 1) + "], " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 2) + "], " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 3) + "])\n";
				break;
			case sf::Buffer::Component::Scale:
				out += "#define " + std::string(mb.name) + "_LOAD_SCALE " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 0) + "]\n";
				break;
			case sf::Buffer::Component::SpawnTime:
				out += "#define " + std::string(mb.name) + "_LOAD_SPAWN_TIME " +
					std::string(mb.name) + "[gl_InstanceID * " + std::to_string(stride) + " + " + std::to_string(baseOffset + 0) + "]\n";
				break;
			default:
				assert(!"Buffer component not handled");
				break;
			}
		}
		return out;
	}

	std::string GenerateBufferShaderHeader(const sf::Material& material, Buffer::Layout particleBufferLayout, int descriptorSet)
	{
		std::string out = "";
		for (uint32_t i = 0; i < material.buffers.size(); i++)
			out += GenerateBufferDeclaration(material.buffers[i], i, descriptorSet);
		if (particleBufferLayout.GetBitmask() != 0u)
			out += GenerateBufferDeclaration({ "PARTICLES", nullptr, particleBufferLayout, 0, sf::DataType::f32 }, (uint32_t) material.buffers.size(), descriptorSet);
		return out;
	}

	static std::string ReadShaderFile(const std::string& filePath)
	{
		std::ifstream ifs(filePath + ".glsl");
		if (ifs.fail())
			std::cout << "[ShaderSource] Could not read shader file: " << filePath << ".glsl" << std::endl;
		return std::string((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
	}

	static bool HasImpostorDraw(const std::string& fragShaderSource)
	{
		static const std::regex functionRegex(R"(\bvoid\s+ImpostorDraw\s*\()");
		return std::regex_search(fragShaderSource, functionRegex);
	}

	/* The vertex shader's outputs as globals. The impostor's quad has other varyings, but the fragment shader still has to
	compile with these. impostor.frag sets fWorldPos, so it's always there */
	static std::string GenerateVaryingGlobals(const std::string& vertShaderSource)
	{
		static const std::regex outputRegex(R"((^|\n)[ \t]*(layout\s*\([^)]*\)\s*)?((flat|smooth|noperspective|centroid|sample)\s+)*out\s+(\w+)\s+(\w+)\s*(\[[^\]]*\])?\s*;)");
		std::string out = "";
		bool hasWorldPos = false;
		for (std::sregex_iterator it(vertShaderSource.begin(), vertShaderSource.end(), outputRegex); it != std::sregex_iterator(); it++)
		{
			const std::smatch& output = *it;
			out += output.str(5) + " " + output.str(6) + output.str(7) + ";\n";
			hasWorldPos = hasWorldPos || output.str(6) == "fWorldPos";
		}
		return hasWorldPos ? out : out + "vec3 fWorldPos;\n";
	}

	static std::string RemoveInputs(const std::string& fragShaderSource)
	{
		static const std::regex inputRegex(R"((^|\n)[ \t]*(layout\s*\([^)]*\)\s*)?((flat|smooth|noperspective|centroid|sample)\s+)*in(\s+\w+\s+\w+\s*(\[[^\]]*\])?)?\s*;)");
		return std::regex_replace(fragShaderSource, inputRegex, "$1");
	}

	/* Makes main a function that isn't called, so another main can go after it */
	static std::string RenameMain(const std::string& fragShaderSource)
	{
		return "#define main MaterialMain\n" + fragShaderSource + "\n#undef main\n";
	}

	std::string GetVertShaderFilePath(const sf::Material& material, Renderer::ShaderPart part)
	{
		return part == Renderer::ShaderPart::Impostor ? "assets/shaders/impostor.vert" : material.vertShaderFilePath;
	}

	std::string GetFragShaderFilePath(const sf::Material& material, Renderer::ShaderPart part)
	{
		return part == Renderer::ShaderPart::Impostor ? "assets/shaders/impostor.frag" : material.fragShaderFilePath;
	}

	std::string ResolveImpostorSplit(const sf::Material& material, Renderer::ShaderPart part, const std::string& fragShaderSource)
	{
		if (part == Renderer::ShaderPart::Impostor)
		{
			std::string materialSource = ReadShaderFile(material.fragShaderFilePath);
			if (!HasImpostorDraw(materialSource))
				return "vec3 fWorldPos;\nvoid ImpostorDraw() {}\n" + fragShaderSource;
			return GenerateVaryingGlobals(ReadShaderFile(material.vertShaderFilePath)) + RenameMain(RemoveInputs(materialSource)) + fragShaderSource;
		}
		if (part == Renderer::ShaderPart::Bake && HasImpostorDraw(fragShaderSource))
			return RenameMain(fragShaderSource) + "void main()\n{\n\tImpostorBake();\n}\n";
		return fragShaderSource;
	}
}
