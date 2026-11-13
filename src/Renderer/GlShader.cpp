#include "GlShader.h"
#include "ShaderSource.h"

#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <cassert>
#include <cstring>


uint32_t sf::GlShader::CheckLinkStatusAndReturnProgram(uint32_t program, bool outputErrorMessages)
{
	if (glGetError() != GL_NO_ERROR)
		return 0;

	GLint linkStatus;
	glGetProgramiv(program, GL_LINK_STATUS, &linkStatus);
	if (linkStatus != 0)
		return program;
	if (outputErrorMessages)
	{
		GLint infoLogLength;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &infoLogLength);

		// Info log length includes the null terminator, so 1 means that the info log is an
		// empty string.
		if (infoLogLength > 1)
		{
			std::vector<GLchar> infoLog(infoLogLength);
			glGetProgramInfoLog(program, static_cast<GLsizei>(infoLog.size()), nullptr,
				&infoLog[0]);
			std::cout << "[GlShader] Program link failed: " << &infoLog[0];
		}
		else
			std::cout << "[GlShader] Program link failed. <Empty log message>";
	}

	glDeleteProgram(program);
	return 0;
}

uint32_t sf::GlShader::CompileShader(uint32_t type, const std::string& source)
{
	std::string messageType;
	switch (type)
	{
	case GL_VERTEX_SHADER:
		messageType = "vertex";
		break;
	case GL_FRAGMENT_SHADER:
		messageType = "fragment";
		break;
	case GL_COMPUTE_SHADER:
		messageType = "compute";
		break;
	default:
		messageType = "unknown";
		break;
	}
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
		char* message = (char*)alloca(length * sizeof(char));
		glGetShaderInfoLog(id, length, &length, message);
		std::cout << "[GlShader] Failed to compile " << messageType << " shader" << std::endl;
		std::cout << message << std::endl;
		glDeleteShader(id);
		return 0;
	}
	return id;
}

void sf::GlShader::Create(const Material& material, Buffer::Layout vertexBufferLayout)
{
	if (material.UsesMeshShader())
	{
		if (material.UsesTaskShader())
			m_taskFileName = material.taskShaderFilePath + ".glsl";
		m_meshFileName = material.meshShaderFilePath + ".glsl";
		m_fragFileName = material.fragShaderFilePath + ".glsl";
		if (material.UsesTaskShader())
			std::cout << "[GlShader] Creating shader from files: " << m_taskFileName << ", " << m_meshFileName + ", " << m_fragFileName << std::endl;
		else
			std::cout << "[GlShader] Creating shader from files: " << m_meshFileName + ", " << m_fragFileName << std::endl;
		Delete();
		std::ifstream ifs, ifs2, ifs3;
		if (material.UsesTaskShader())
			ifs = std::ifstream(m_taskFileName);
		ifs2 = std::ifstream(m_meshFileName);
		ifs3 = std::ifstream(m_fragFileName);
		if (material.UsesTaskShader())
			if (ifs.fail())
				std::cout << "[GlShader] Could not read task shader file: " << m_taskFileName << std::endl;
		if (ifs2.fail())
			std::cout << "[GlShader] Could not read mesh shader file: " << m_meshFileName << std::endl;
		if (ifs3.fail())
			std::cout << "[GlShader] Could not read fragment shader file: " << m_fragFileName << std::endl;
		std::string taskShaderSource, meshShaderSource, fragShaderSource;
		if (material.UsesTaskShader())
			taskShaderSource = std::string((std::istreambuf_iterator<char>(ifs)),
				(std::istreambuf_iterator<char>()));
		meshShaderSource = std::string((std::istreambuf_iterator<char>(ifs2)),
			(std::istreambuf_iterator<char>()));
		fragShaderSource = std::string((std::istreambuf_iterator<char>(ifs3)),
			(std::istreambuf_iterator<char>()));
		if (material.UsesTaskShader())
		{
			taskShaderSource = ShaderSource::GenerateBufferShaderHeader(material) + taskShaderSource;
			taskShaderSource = "#version 460\n#extension GL_NV_mesh_shader : require\n" + taskShaderSource;
		}
		meshShaderSource = ShaderSource::GenerateBufferShaderHeader(material) + meshShaderSource;
		meshShaderSource = "#version 460\n#extension GL_NV_mesh_shader : require\n" + meshShaderSource;
		fragShaderSource = "#version 460\nlayout(location = 0) out vec4 OUT_COLOR;\n" + fragShaderSource;
		if (material.UsesTaskShader())
			ShaderSource::ResolveIncludes(taskShaderSource);
		ShaderSource::ResolveIncludes(meshShaderSource);
		ShaderSource::ResolveIncludes(fragShaderSource);

		gl_id = glCreateProgram();
		std::cout << "[GlShader] Created program with id " << gl_id << std::endl;
		uint32_t ts, ms, fs;
		if (material.UsesTaskShader())
			ts = CompileShader(GL_TASK_SHADER_NV, taskShaderSource);
		ms = CompileShader(GL_MESH_SHADER_NV, meshShaderSource);
		fs = CompileShader(GL_FRAGMENT_SHADER, fragShaderSource);

		if (material.UsesTaskShader())
			if (!ts)
				std::cout << taskShaderSource << std::endl;
		if (!ms)
			std::cout << meshShaderSource << std::endl;
		if (!fs)
			std::cout << fragShaderSource << std::endl;

		if (material.UsesTaskShader())
			glAttachShader(gl_id, ts);
		glAttachShader(gl_id, ms);
		glAttachShader(gl_id, fs);
		glLinkProgram(gl_id);
		CheckLinkStatusAndReturnProgram(gl_id, true);
		glValidateProgram(gl_id);

		if (material.UsesTaskShader())
			glDeleteShader(ts);
		glDeleteShader(ms);
		glDeleteShader(fs);
		return;
	}
	m_vertFileName = material.vertShaderFilePath + ".glsl";
	if (material.UsesTessellation())
	{
		m_tescFileName = material.tescShaderFilePath + ".glsl";
		m_teseFileName = material.teseShaderFilePath + ".glsl";
	}
	m_fragFileName = material.fragShaderFilePath + ".glsl";
	std::cout << "[GlShader] Creating shader from files: " << m_vertFileName << ", " << (material.UsesTessellation() ? m_tescFileName + ", " + m_teseFileName + ", " : "") << m_fragFileName << std::endl;

	Delete();

	std::ifstream ifs, ifs2, ifs3, ifs4;
	ifs = std::ifstream(m_vertFileName);
	if (material.UsesTessellation())
	{
		ifs2 = std::ifstream(m_tescFileName);
		ifs3 = std::ifstream(m_teseFileName);
	}
	ifs4 = std::ifstream(m_fragFileName);

	if (ifs.fail())
		std::cout << "[GlShader] Could not read vertex shader file: " << m_vertFileName << std::endl;
	if (material.UsesTessellation())
	{
		if (ifs2.fail())
			std::cout << "[GlShader] Could not read tessellation control shader file: " << m_tescFileName << std::endl;
		if (ifs3.fail())
			std::cout << "[GlShader] Could not read tessellation evaluation shader file: " << m_teseFileName << std::endl;
	}
	if (ifs4.fail())
		std::cout << "[GlShader] Could not read fragment shader file: " << m_fragFileName << std::endl;

	std::string vertShaderSource, tescShaderSource, teseShaderSource, fragShaderSource;
	vertShaderSource = std::string((std::istreambuf_iterator<char>(ifs)),
		(std::istreambuf_iterator<char>()));
	if (material.UsesTessellation())
	{
		tescShaderSource = std::string((std::istreambuf_iterator<char>(ifs2)),
			(std::istreambuf_iterator<char>()));
		teseShaderSource = std::string((std::istreambuf_iterator<char>(ifs3)),
			(std::istreambuf_iterator<char>()));
	}
	fragShaderSource = std::string((std::istreambuf_iterator<char>(ifs4)),
		(std::istreambuf_iterator<char>()));

	vertShaderSource = ShaderSource::GenerateBufferShaderHeader(material) + vertShaderSource;
	vertShaderSource = ShaderSource::GenerateVertexAttributeShaderHeader(vertexBufferLayout) + vertShaderSource;
	vertShaderSource = "#version 460\n" + vertShaderSource;
	if (material.UsesTessellation())
	{
		tescShaderSource = ShaderSource::GenerateVertexAttributeShaderHeader(vertexBufferLayout, false) + tescShaderSource;
		tescShaderSource = "layout (vertices=" + std::to_string(material.tessPatchVertexCount) + ") out;\n#define VERTICES_PER_PATCH " +
			std::to_string(material.tessPatchVertexCount) + std::string("\n") + tescShaderSource;
		tescShaderSource = "#version 460\n" + tescShaderSource;
		teseShaderSource = ShaderSource::GenerateVertexAttributeShaderHeader(vertexBufferLayout, false) + teseShaderSource;
		teseShaderSource = "layout (" + std::string(material.tessPatchVertexCount == 3 ? "triangles" : "quads") + ", " + material.tessSpacing + ", " + material.tessWinding + ") in;\n#define VERTICES_PER_PATCH " +
			std::to_string(material.tessPatchVertexCount) + std::string("\n") + teseShaderSource;
		teseShaderSource = "#version 460\n" + teseShaderSource;
	}
	fragShaderSource = "#version 460\nlayout(location = 0) out vec4 OUT_COLOR;\n" + fragShaderSource;

	ShaderSource::ResolveIncludes(vertShaderSource);
	if (material.UsesTessellation())
	{
		ShaderSource::ResolveIncludes(tescShaderSource);
		ShaderSource::ResolveIncludes(teseShaderSource);
	}
	ShaderSource::ResolveIncludes(fragShaderSource);

	gl_id = glCreateProgram();
	std::cout << "[GlShader] Created program with id " << gl_id << std::endl;
	uint32_t vs, tcs, tes, fs;
	vs = CompileShader(GL_VERTEX_SHADER, vertShaderSource);
	if (material.UsesTessellation())
	{
		tcs = CompileShader(GL_TESS_CONTROL_SHADER, tescShaderSource);
		tes = CompileShader(GL_TESS_EVALUATION_SHADER, teseShaderSource);
	}
	fs = CompileShader(GL_FRAGMENT_SHADER, fragShaderSource);

	if (!vs)
		std::cout << vertShaderSource << std::endl;
	if (material.UsesTessellation())
	{
		if (!tcs)
			std::cout << tescShaderSource << std::endl;
		if (!tes)
			std::cout << teseShaderSource << std::endl;
	}
	if (!fs)
		std::cout << fragShaderSource << std::endl;

	glAttachShader(gl_id, vs);
	if (material.UsesTessellation())
	{
		glAttachShader(gl_id, tcs);
		glAttachShader(gl_id, tes);
	}
	glAttachShader(gl_id, fs);
	glLinkProgram(gl_id);
	CheckLinkStatusAndReturnProgram(gl_id, true);
	glValidateProgram(gl_id);

	glDeleteShader(vs);
	if (material.UsesTessellation())
	{
		glDeleteShader(tcs);
		glDeleteShader(tes);
	}
	glDeleteShader(fs);
}

void sf::GlShader::CreateComputeFromFile(const std::string& computeShaderPath)
{
	std::string computeShaderPathGlsl = computeShaderPath + ".glsl";
	std::cout << "[GlShader] Creating compute shader from file: " << computeShaderPathGlsl << std::endl;
	std::ifstream ifs(computeShaderPathGlsl);
	if (ifs.fail())
		std::cout << "[GlShader] Could not read compute shader file: " << computeShaderPathGlsl << std::endl;
	std::string computeShaderSource((std::istreambuf_iterator<char>(ifs)),
		(std::istreambuf_iterator<char>()));
	ShaderSource::ResolveIncludes(computeShaderSource);
	gl_id = glCreateProgram();
	std::cout << "[GlShader] Created program with id " << gl_id << std::endl;
	uint32_t cs = CompileShader(GL_COMPUTE_SHADER, computeShaderSource);
	glAttachShader(gl_id, cs);
	glLinkProgram(gl_id);
	glValidateProgram(gl_id);
	glDeleteShader(cs);
}

void sf::GlShader::Delete()
{
	if (gl_id != -1)
	{
		glDeleteProgram(gl_id);
		uint32_t boundProgram; glGetIntegerv(GL_CURRENT_PROGRAM, (GLint*)&boundProgram);
		if (gl_id == boundProgram)
			glUseProgram(0); // can't leave deleted program bound
		std::cout << "[GlShader] Deleted program with id " << gl_id << std::endl;
	}
	gl_id = -1;
}

void sf::GlShader::Bind() const
{
	assert(gl_id != -1);
	glUseProgram(gl_id);
}

int sf::GlShader::GetUniformLocation(const std::string& name)
{
	if (m_uniformCache.find(name) != m_uniformCache.end() && m_uniformCache[name].location != -1)
		return m_uniformCache[name].location;

	int location = glGetUniformLocation(gl_id, name.c_str());
	if (location == -1)
		std::cout << "[GlShader] Could not get uniform location for '" << name << "' in shader " << m_vertFileName << "-" << m_fragFileName << std::endl;

	m_uniformCache[name].location = location;
	return location;
}

int sf::GlShader::GetOrAssignTextureIndex(const std::string& name)
{
	if (m_uniformCache[name].textureIndex != -1)
	{
		return m_uniformCache[name].textureIndex;
	}
	m_uniformCache[name].textureIndex = m_textureIndexCounter;
	m_textureIndexCounter++;
	return m_textureIndexCounter - 1;
}

void sf::GlShader::SetUniformMatrix4fv(const std::string& name, const float* pointer, uint32_t number)
{
	glUniformMatrix4fv(GetUniformLocation(name), number, GL_FALSE, pointer);
}
void sf::GlShader::SetUniform1fv(const std::string& name, const float* pointer, uint32_t number)
{
	glUniform1fv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform2fv(const std::string& name, const float* pointer, uint32_t number)
{
	glUniform2fv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform3fv(const std::string& name, const float* pointer, uint32_t number)
{
	glUniform3fv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform4fv(const std::string& name, const float* pointer, uint32_t number)
{
	glUniform4fv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform1iv(const std::string& name, const int32_t* pointer, uint32_t number)
{
	glUniform1iv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform2iv(const std::string& name, const int32_t* pointer, uint32_t number)
{
	glUniform2iv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform3iv(const std::string& name, const int32_t* pointer, uint32_t number)
{
	glUniform3iv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform4iv(const std::string& name, const int32_t* pointer, uint32_t number)
{
	glUniform4iv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform1uiv(const std::string& name, const uint32_t* pointer, uint32_t number)
{
	glUniform1uiv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform2uiv(const std::string& name, const uint32_t* pointer, uint32_t number)
{
	glUniform2uiv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform3uiv(const std::string& name, const uint32_t* pointer, uint32_t number)
{
	glUniform3uiv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform4uiv(const std::string& name, const uint32_t* pointer, uint32_t number)
{
	glUniform4uiv(GetUniformLocation(name), number, pointer);
}
void sf::GlShader::SetUniform1f(const std::string& name, float value)
{
	glUniform1f(GetUniformLocation(name), value);
}
void sf::GlShader::SetUniform1i(const std::string& name, int32_t value)
{
	glUniform1i(GetUniformLocation(name), value);
}
void sf::GlShader::SetUniform1u(const std::string& name, uint32_t value)
{
	glUniform1ui(GetUniformLocation(name), value);
}