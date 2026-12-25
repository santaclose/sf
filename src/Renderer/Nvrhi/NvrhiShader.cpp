#include "NvrhiShader.h"

#include <iostream>
#include <sstream>
#include <fstream>
#include <regex>
#include <memory>
#include <cstring>
#include <cassert>

#include <glslang/Public/ShaderLang.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <Renderer/ShaderSource.h>
#include <Renderer/Nvrhi/NvrhiContext.h>

/* GL type enums reported by glslang reflection */
#define SF_GL_FLOAT 0x1406
#define SF_GL_FLOAT_VEC2 0x8B50
#define SF_GL_FLOAT_VEC3 0x8B51
#define SF_GL_FLOAT_VEC4 0x8B52
#define SF_GL_INT 0x1404
#define SF_GL_INT_VEC2 0x8B53
#define SF_GL_INT_VEC3 0x8B54
#define SF_GL_INT_VEC4 0x8B55
#define SF_GL_BOOL 0x8B56
#define SF_GL_BOOL_VEC2 0x8B57
#define SF_GL_BOOL_VEC3 0x8B58
#define SF_GL_BOOL_VEC4 0x8B59
#define SF_GL_UNSIGNED_INT 0x1405
#define SF_GL_UNSIGNED_INT_VEC2 0x8DC6
#define SF_GL_UNSIGNED_INT_VEC3 0x8DC7
#define SF_GL_UNSIGNED_INT_VEC4 0x8DC8
#define SF_GL_FLOAT_MAT2 0x8B5A
#define SF_GL_FLOAT_MAT3 0x8B5B
#define SF_GL_FLOAT_MAT4 0x8B5C

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		enum class ScalarKind { Float, Int, Uint, Bool, Unsupported };

		/* Matrices are column major with every column padded to 16 bytes like in std140 */
		void GetUniformTypeInfo(uint32_t glType, ScalarKind& kind, uint32_t& componentCount, uint32_t& columnCount)
		{
			columnCount = 1;
			switch (glType)
			{
			case SF_GL_FLOAT_MAT2: kind = ScalarKind::Float; componentCount = 2; columnCount = 2; return;
			case SF_GL_FLOAT_MAT3: kind = ScalarKind::Float; componentCount = 3; columnCount = 3; return;
			case SF_GL_FLOAT_MAT4: kind = ScalarKind::Float; componentCount = 4; columnCount = 4; return;
			case SF_GL_FLOAT: kind = ScalarKind::Float; componentCount = 1; return;
			case SF_GL_FLOAT_VEC2: kind = ScalarKind::Float; componentCount = 2; return;
			case SF_GL_FLOAT_VEC3: kind = ScalarKind::Float; componentCount = 3; return;
			case SF_GL_FLOAT_VEC4: kind = ScalarKind::Float; componentCount = 4; return;
			case SF_GL_INT: kind = ScalarKind::Int; componentCount = 1; return;
			case SF_GL_INT_VEC2: kind = ScalarKind::Int; componentCount = 2; return;
			case SF_GL_INT_VEC3: kind = ScalarKind::Int; componentCount = 3; return;
			case SF_GL_INT_VEC4: kind = ScalarKind::Int; componentCount = 4; return;
			case SF_GL_UNSIGNED_INT: kind = ScalarKind::Uint; componentCount = 1; return;
			case SF_GL_UNSIGNED_INT_VEC2: kind = ScalarKind::Uint; componentCount = 2; return;
			case SF_GL_UNSIGNED_INT_VEC3: kind = ScalarKind::Uint; componentCount = 3; return;
			case SF_GL_UNSIGNED_INT_VEC4: kind = ScalarKind::Uint; componentCount = 4; return;
			case SF_GL_BOOL: kind = ScalarKind::Bool; componentCount = 1; return;
			case SF_GL_BOOL_VEC2: kind = ScalarKind::Bool; componentCount = 2; return;
			case SF_GL_BOOL_VEC3: kind = ScalarKind::Bool; componentCount = 3; return;
			case SF_GL_BOOL_VEC4: kind = ScalarKind::Bool; componentCount = 4; return;
			default: kind = ScalarKind::Unsupported; componentCount = 0; return;
			}
		}

		template <typename T>
		void WriteUniformValues(uint8_t* block, const ShaderUniform& uniform, const T* values, uint32_t valueCount)
		{
			ScalarKind kind;
			uint32_t componentCount, columnCount;
			GetUniformTypeInfo(uniform.glType, kind, componentCount, columnCount);
			for (uint32_t i = 0; i < componentCount * columnCount && i < valueCount; i++)
			{
				uint8_t* target = block + uniform.offset + (i / componentCount) * 16 + (i % componentCount) * 4;
				switch (kind)
				{
				case ScalarKind::Float: { float v = (float) values[i]; memcpy(target, &v, 4); break; }
				case ScalarKind::Int: { int32_t v = (int32_t) values[i]; memcpy(target, &v, 4); break; }
				case ScalarKind::Uint: { uint32_t v = (uint32_t) values[i]; memcpy(target, &v, 4); break; }
				case ScalarKind::Bool: { uint32_t v = values[i] != (T) 0 ? 1u : 0u; memcpy(target, &v, 4); break; }
				default: break;
				}
			}
		}

		EShLanguage GetLanguage(nvrhi::ShaderType type)
		{
			switch (type)
			{
			case nvrhi::ShaderType::Vertex: return EShLangVertex;
			case nvrhi::ShaderType::Hull: return EShLangTessControl;
			case nvrhi::ShaderType::Domain: return EShLangTessEvaluation;
			case nvrhi::ShaderType::Pixel: return EShLangFragment;
			case nvrhi::ShaderType::Compute: return EShLangCompute;
			case nvrhi::ShaderType::Mesh: return EShLangMesh;
			default:
				assert(!"Shader stage not supported");
				return EShLangVertex;
			}
		}

		void PrintNumberedSource(const std::string& source)
		{
			std::istringstream stream(source);
			std::string line;
			uint32_t lineNumber = 1;
			while (std::getline(stream, line))
				std::cout << lineNumber++ << ": " << line << std::endl;
		}

		struct StageSource
		{
			nvrhi::ShaderType type;
			std::string source;
			std::string debugName;
			nvrhi::ShaderHandle* output;
		};

		bool CompileStages(std::vector<StageSource>& stages, ShaderProgram* reflectionOut)
		{
			const EShMessages messages = (EShMessages) (EShMsgSpvRules | EShMsgVulkanRules);
			std::vector<std::unique_ptr<glslang::TShader>> shaders;
			glslang::TProgram program;
			for (StageSource& stage : stages)
			{
				shaders.push_back(std::make_unique<glslang::TShader>(GetLanguage(stage.type)));
				glslang::TShader& shader = *shaders.back();
				const char* sourceText = stage.source.c_str();
				const char* sourceName = stage.debugName.c_str();
				shader.setStringsWithLengthsAndNames(&sourceText, nullptr, &sourceName, 1);
				shader.setEnvInput(glslang::EShSourceGlsl, GetLanguage(stage.type), glslang::EShClientVulkan, 100);
				shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
				shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
				/* Allows OpenGL style loose uniforms, gl_VertexID and gl_InstanceID */
				shader.setEnvInputVulkanRulesRelaxed();
				shader.setGlobalUniformSet(MaterialDescriptorSet);
				shader.setGlobalUniformBinding(0);
				/* OpenGL matches stage interfaces by name, SPIR-V needs locations, the linked program assigns matching ones */
				shader.setAutoMapLocations(true);
				if (!shader.parse(GetDefaultResources(), 460, false, messages))
				{
					std::cout << "[NvrhiShader] Failed to compile " << stage.debugName << std::endl;
					std::cout << shader.getInfoLog() << std::endl;
					PrintNumberedSource(stage.source);
					return false;
				}
				program.addShader(&shader);
			}

			if (!program.link(messages) || !program.mapIO())
			{
				std::cout << "[NvrhiShader] Failed to link " << stages[0].debugName << std::endl;
				std::cout << program.getInfoLog() << std::endl;
				return false;
			}

			for (StageSource& stage : stages)
			{
				std::vector<uint32_t> spirv;
				glslang::SpvOptions options;
#ifdef SF_DEBUG
				options.generateDebugInfo = true;
#endif
				glslang::GlslangToSpv(*program.getIntermediate(GetLanguage(stage.type)), spirv, &options);
				nvrhi::ShaderDesc desc;
				desc.shaderType = stage.type;
				desc.debugName = stage.debugName;
				desc.entryName = "main";
				*stage.output = GetDevice()->createShader(desc, spirv.data(), spirv.size() * sizeof(uint32_t));
				if (!*stage.output)
					return false;
			}

			if (reflectionOut == nullptr)
				return true;

			program.buildReflection();
			int defaultBlockIndex = -1;
			for (int i = 0; i < program.getNumUniformBlocks(); i++)
			{
				if (program.getUniformBlock(i).name.find("DefaultUniformBlock") != std::string::npos)
				{
					defaultBlockIndex = i;
					reflectionOut->uniformBlockSize = (uint32_t) program.getUniformBlock(i).size;
				}
			}
			for (int i = 0; i < program.getNumUniformVariables(); i++)
			{
				const glslang::TObjectReflection& uniform = program.getUniform(i);
				if (defaultBlockIndex < 0 || uniform.index != defaultBlockIndex)
					continue;
				std::string name = uniform.name;
				size_t arrayStart = name.find('[');
				if (arrayStart != std::string::npos)
					name = name.substr(0, arrayStart);
				reflectionOut->uniforms[name] = { (uint32_t) uniform.offset, (uint32_t) uniform.glDefineType };
			}
			return true;
		}

		bool ReadShaderFile(const std::string& filePath, std::string& out)
		{
			std::ifstream ifs(filePath);
			if (ifs.fail())
			{
				std::cout << "[NvrhiShader] Could not read shader file: " << filePath << std::endl;
				return false;
			}
			out = std::string((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
			return true;
		}

		struct UniformInitializer
		{
			std::string value;
		};

		/*
		 * Vulkan GLSL has no combined image samplers in NVRHI and no uniform initializers, so
		 * "uniform sampler2D name;" becomes a separate texture and sampler with a macro that keeps
		 * "texture(name, uv)" working, and initializers are removed and applied on the CPU instead.
		 */
		void RewriteLooseUniforms(std::string& source, std::vector<ShaderTexture>& textures, std::unordered_map<std::string, UniformInitializer>& initializers)
		{
			static const std::regex uniformRegex(R"(^\s*uniform\s+(\w+)\s+(\w+)\s*(=\s*([^;]*))?;(.*)$)");
			static const std::unordered_map<std::string, std::pair<std::string, TextureDimension>> samplerTypes = {
				{ "sampler2D", { "texture2D", TextureDimension::Texture2D } },
				{ "sampler3D", { "texture3D", TextureDimension::Texture3D } },
				{ "samplerCube", { "textureCube", TextureDimension::TextureCube } },
				{ "sampler2DArray", { "texture2DArray", TextureDimension::Texture2DArray } }
			};

			std::istringstream stream(source);
			std::string line, out;
			std::smatch match;
			while (std::getline(stream, line))
			{
				if (!std::regex_match(line, match, uniformRegex))
				{
					out += line + "\n";
					continue;
				}
				std::string type = match[1];
				std::string name = match[2];
				std::unordered_map<std::string, std::pair<std::string, TextureDimension>>::const_iterator samplerType = samplerTypes.find(type);
				if (samplerType != samplerTypes.end())
				{
					const ShaderTexture* texture = nullptr;
					for (const ShaderTexture& existing : textures)
						if (existing.name == name)
							texture = &existing;
					if (texture == nullptr)
					{
						uint32_t binding = 1 + 2 * (uint32_t) textures.size();
						textures.push_back({ name, samplerType->second.second, binding, binding + 1 });
						texture = &textures.back();
					}
					std::string set = std::to_string(MaterialDescriptorSet);
					out += "layout(set = " + set + ", binding = " + std::to_string(texture->textureBinding) + ") uniform " +
						samplerType->second.first + " " + name + "_sfTexture; " +
						"layout(set = " + set + ", binding = " + std::to_string(texture->samplerBinding) + ") uniform sampler " + name + "_sfSampler;\n";
					out += "#define " + name + " " + type + "(" + name + "_sfTexture, " + name + "_sfSampler)\n";
					continue;
				}
				if (type.find("sampler") != std::string::npos)
					std::cout << "[NvrhiShader] Sampler type not supported: " << type << " " << name << std::endl;
				if (match[3].matched)
				{
					initializers[name] = { match[4] };
					out += "uniform " + type + " " + name + ";" + std::string(match[5]) + "\n";
					continue;
				}
				out += line + "\n";
			}
			source = out;
		}

		/* Parses initializers like "true", "0.5" or "vec3(1.0, 1.0, 1.0)" */
		std::vector<float> ParseInitializer(const std::string& text)
		{
			std::string inner = text;
			size_t open = inner.find('(');
			size_t close = inner.rfind(')');
			if (open != std::string::npos && close != std::string::npos && close > open)
				inner = inner.substr(open + 1, close - open - 1);
			std::vector<float> values;
			std::istringstream stream(inner);
			std::string token;
			while (std::getline(stream, token, ','))
			{
				token.erase(0, token.find_first_not_of(" \t"));
				token.erase(token.find_last_not_of(" \t") + 1);
				if (token == "true")
					values.push_back(1.0f);
				else if (token == "false")
					values.push_back(0.0f);
				else
					values.push_back(strtof(token.c_str(), nullptr));
			}
			return values;
		}

		void InsertAfterVersion(std::string& source, const std::string& text)
		{
			size_t lineEnd = source.find('\n');
			assert(source.compare(0, 8, "#version") == 0 && lineEnd != std::string::npos);
			source.insert(lineEnd + 1, text);
		}

		/* The viewport is flipped to keep OpenGL clip space, which flips the sign of screen space y derivatives.
		Depth isn't, cameraMatrix maps it from 0 to 1 like the depth buffer, see clipSpaceDepthCorrection */
		std::string AssembleFragmentSource(const Material& material, ShaderPart part, const std::string& fragSource)
		{
			return "#version 460\n#define dFdy(p) (-dFdy(p))\n#define CLIP_DEPTH_ZERO_TO_ONE\nlayout(location = 0) out vec4 OUT_COLOR;\n" +
				ShaderSource::ResolveImpostorSplit(material, part, fragSource);
		}

		bool CompileProgram(std::vector<StageSource>& stages, ShaderProgram& programOut)
		{
			std::unordered_map<std::string, UniformInitializer> initializers;
			for (StageSource& stage : stages)
			{
				InsertAfterVersion(stage.source, "#define SF_VULKAN 1\n");
				ShaderSource::ResolveIncludes(stage.source);
				RewriteLooseUniforms(stage.source, programOut.textures, initializers);
			}

			if (!CompileStages(stages, &programOut))
				return false;

			programOut.uniformDefaults.assign(programOut.uniformBlockSize, 0);
			for (const std::pair<const std::string, UniformInitializer>& initializerPair : initializers)
			{
				std::unordered_map<std::string, ShaderUniform>::iterator uniform = programOut.uniforms.find(initializerPair.first);
				if (uniform == programOut.uniforms.end())
					continue; // not used by the shader
				std::vector<float> values = ParseInitializer(initializerPair.second.value);
				if (values.size() == 1)
					values.resize(4, values[0]);
				WriteUniform(programOut.uniformDefaults.data(), uniform->second, values.data(), (uint32_t) values.size());
			}
			return true;
		}

		/*
		 * Mesh shaders are written for GL_NV_mesh_shader, Vulkan through NVRHI uses GL_EXT_mesh_shader.
		 * EXT needs the output counts before any output is written, while NV shaders write the primitive
		 * count at the end, so outputs go to shared memory first and are copied after the shader's main.
		 * Only gl_Position and triangle outputs are translated.
		 */
		bool TranslateNvMeshShader(std::string& source, const std::string& debugName)
		{
			static const std::regex limitsRegex(R"(layout\s*\(\s*max_vertices\s*=\s*([^,]+?)\s*,\s*max_primitives\s*=\s*([^)]+?)\s*\)\s*out\s*;)");
			static const std::regex nonTriangleRegex(R"(layout\s*\(\s*(points|lines)\s*\)\s*out)");
			std::smatch match;
			if (!std::regex_search(source, match, limitsRegex))
			{
				std::cout << "[NvrhiShader] " << debugName << ": expected layout(max_vertices = ..., max_primitives = ...) out;" << std::endl;
				return false;
			}
			if (std::regex_search(source, nonTriangleRegex))
			{
				std::cout << "[NvrhiShader] " << debugName << ": only triangle mesh shader output is supported" << std::endl;
				return false;
			}
			std::string outputs = match.str(0) + "\n"
				"#define SF_MAX_VERTICES (" + match.str(1) + ")\n"
				"#define SF_MAX_PRIMITIVES (" + match.str(2) + ")\n"
				"struct SfMeshVertex { vec4 position; };\n"
				"shared SfMeshVertex sf_meshVertices[SF_MAX_VERTICES];\n"
				"shared uint sf_primitiveIndices[SF_MAX_PRIMITIVES * 3];\n"
				"shared uint sf_primitiveCount;\n";
			source = match.prefix().str() + outputs + match.suffix().str();

			source = std::regex_replace(source, std::regex(R"(\bgl_MeshVerticesNV\b)"), "sf_meshVertices");
			source = std::regex_replace(source, std::regex(R"(\.\s*gl_Position\b)"), ".position");
			source = std::regex_replace(source, std::regex(R"(\bgl_PrimitiveIndicesNV\b)"), "sf_primitiveIndices");
			source = std::regex_replace(source, std::regex(R"(\bgl_PrimitiveCountNV\b)"), "sf_primitiveCount");
			source = std::regex_replace(source, std::regex(R"(\bvoid\s+main\s*\()"), "void sf_meshMain(");

			source += "\n"
				"void main()\n"
				"{\n"
				"\tconst uint sfThreadCount = gl_WorkGroupSize.x * gl_WorkGroupSize.y * gl_WorkGroupSize.z;\n"
				"\tif (gl_LocalInvocationIndex == 0)\n"
				"\t\tsf_primitiveCount = 0;\n"
				"\tbarrier();\n"
				"\tsf_meshMain();\n"
				"\tbarrier();\n"
				"\tuint sfPrimitiveCount = min(sf_primitiveCount, uint(SF_MAX_PRIMITIVES));\n"
				"\tSetMeshOutputsEXT(uint(SF_MAX_VERTICES), sfPrimitiveCount);\n"
				"\tfor (uint i = gl_LocalInvocationIndex; i < uint(SF_MAX_VERTICES); i += sfThreadCount)\n"
				"\t\tgl_MeshVerticesEXT[i].gl_Position = sf_meshVertices[i].position;\n"
				"\tfor (uint i = gl_LocalInvocationIndex; i < sfPrimitiveCount; i += sfThreadCount)\n"
				"\t\tgl_PrimitiveTriangleIndicesEXT[i] = uvec3(sf_primitiveIndices[i * 3], sf_primitiveIndices[i * 3 + 1], sf_primitiveIndices[i * 3 + 2]);\n"
				"}\n";
			return true;
		}

		bool CreateMeshProgram(const Material& material, ShaderPart part, ShaderProgram& programOut)
		{
			if (material.UsesTaskShader())
			{
				std::cout << "[NvrhiShader] Task shaders are not supported by the NVRHI backend yet" << std::endl;
				return false;
			}
			std::string meshSource, fragSource;
			bool filesRead = ReadShaderFile(material.meshShaderFilePath + ".glsl", meshSource);
			filesRead = ReadShaderFile(material.fragShaderFilePath + ".glsl", fragSource) && filesRead;
			if (!filesRead)
				return false;
			std::cout << "[NvrhiShader] Creating shader from files: " << material.meshShaderFilePath << ".glsl, " << material.fragShaderFilePath << ".glsl" << std::endl;

			/* Includes are resolved first so the translation also sees included code */
			ShaderSource::ResolveIncludes(meshSource);
			if (!TranslateNvMeshShader(meshSource, material.meshShaderFilePath))
				return false;
			meshSource = "#version 460\n#extension GL_EXT_mesh_shader : require\n" +
				ShaderSource::GenerateBufferShaderHeader(material, 0u, MaterialBufferDescriptorSet) + meshSource;

			std::vector<StageSource> stages;
			stages.push_back({ nvrhi::ShaderType::Mesh, meshSource, material.meshShaderFilePath, std::addressof(programOut.mesh) });
			stages.push_back({ nvrhi::ShaderType::Pixel, AssembleFragmentSource(material, part, fragSource), material.fragShaderFilePath, std::addressof(programOut.fragment) });
			return CompileProgram(stages, programOut);
		}
	}
}

void sf::Renderer::Nvrhi::InitializeShaderCompiler()
{
	glslang::InitializeProcess();
}

void sf::Renderer::Nvrhi::TerminateShaderCompiler()
{
	glslang::FinalizeProcess();
}

bool sf::Renderer::Nvrhi::CreateProgram(const Material& material, const ShaderVariant& variant, ShaderProgram& programOut)
{
	if (material.UsesMeshShader() && variant.part != ShaderPart::Impostor)
		return CreateMeshProgram(material, variant.part, programOut);

	bool usesTessellation = GetPipelineMaterial(material, variant.part).UsesTessellation();
	std::string vertShaderFilePath = ShaderSource::GetVertShaderFilePath(material, variant.part);
	std::string fragShaderFilePath = ShaderSource::GetFragShaderFilePath(material, variant.part);
	std::string vertSource, tescSource, teseSource, fragSource;
	bool filesRead = ReadShaderFile(vertShaderFilePath + ".glsl", vertSource);
	if (usesTessellation)
	{
		filesRead = ReadShaderFile(material.tescShaderFilePath + ".glsl", tescSource) && filesRead;
		filesRead = ReadShaderFile(material.teseShaderFilePath + ".glsl", teseSource) && filesRead;
	}
	filesRead = ReadShaderFile(fragShaderFilePath + ".glsl", fragSource) && filesRead;
	if (!filesRead)
		return false;
	std::cout << "[NvrhiShader] Creating shader from files: " << vertShaderFilePath << ".glsl, " <<
		(usesTessellation ? material.tescShaderFilePath + ".glsl, " + material.teseShaderFilePath + ".glsl, " : "") <<
		fragShaderFilePath << ".glsl" << std::endl;

	/* Same assembly as GlShader */
	vertSource = "#version 460\n" +
		ShaderSource::GenerateVertexAttributeShaderHeader(variant.vertexBufferLayout) +
		ShaderSource::GenerateBufferShaderHeader(material, variant.particleBufferLayout, MaterialBufferDescriptorSet) +
		vertSource;
	if (usesTessellation)
	{
		std::string patchVertexCount = std::to_string(material.tessPatchVertexCount);
		tescSource = "#version 460\nlayout (vertices=" + patchVertexCount + ") out;\n#define VERTICES_PER_PATCH " + patchVertexCount + "\n" +
			ShaderSource::GenerateVertexAttributeShaderHeader(variant.vertexBufferLayout, false) + tescSource;
		/* Vulkan's tessellation domain origin is upper left instead of lower left, which reverses the generated winding */
		std::string winding = material.tessWinding == "cw" ? "ccw" : material.tessWinding == "ccw" ? "cw" : material.tessWinding;
		teseSource = "#version 460\nlayout (" + std::string(material.tessPatchVertexCount == 3 ? "triangles" : "quads") + ", " +
			material.tessSpacing + ", " + winding + ") in;\n#define VERTICES_PER_PATCH " + patchVertexCount + "\n" +
			ShaderSource::GenerateVertexAttributeShaderHeader(variant.vertexBufferLayout, false) + teseSource;
	}
	fragSource = AssembleFragmentSource(material, variant.part, fragSource);

	std::vector<StageSource> stages;
	stages.push_back({ nvrhi::ShaderType::Vertex, vertSource, vertShaderFilePath, std::addressof(programOut.vertex) });
	if (usesTessellation)
	{
		stages.push_back({ nvrhi::ShaderType::Hull, tescSource, material.tescShaderFilePath, std::addressof(programOut.tessControl) });
		stages.push_back({ nvrhi::ShaderType::Domain, teseSource, material.teseShaderFilePath, std::addressof(programOut.tessEvaluation) });
	}
	stages.push_back({ nvrhi::ShaderType::Pixel, fragSource, fragShaderFilePath, std::addressof(programOut.fragment) });

	return CompileProgram(stages, programOut);
}

nvrhi::ShaderHandle sf::Renderer::Nvrhi::CreateShader(nvrhi::ShaderType type, const std::string& source, const char* debugName)
{
	nvrhi::ShaderHandle shader;
	std::vector<StageSource> stages = { { type, source, debugName, std::addressof(shader) } };
	if (!CompileStages(stages, nullptr))
		return nullptr;
	return shader;
}

void sf::Renderer::Nvrhi::WriteUniform(uint8_t* block, const ShaderUniform& uniform, const float* values, uint32_t valueCount)
{
	WriteUniformValues(block, uniform, values, valueCount);
}

void sf::Renderer::Nvrhi::WriteUniform(uint8_t* block, const ShaderUniform& uniform, const int32_t* values, uint32_t valueCount)
{
	WriteUniformValues(block, uniform, values, valueCount);
}
