#pragma once

#include <string>
#include <glad/glad.h>
#include <unordered_map>

#include <Material.h>

#include <BufferLayout.h>

namespace sf {

	class ComputeShader;
	class GlMaterial;

	struct ShaderUniformData {
		int location = -1;
		int textureIndex = -1;
	};

	class GlShader
	{
		friend ComputeShader;
		friend GlMaterial;
	private:
		std::string vertFileName;
		std::string tescFileName;
		std::string teseFileName;
		std::string fragFileName;
		std::string taskFileName;
		std::string meshFileName;
		std::unordered_map<std::string, ShaderUniformData> uniformCache;
		int textureIndexCounter = 0;
	public:
		uint32_t gl_id = -1;
	private:
		static uint32_t CheckLinkStatusAndReturnProgram(uint32_t program, bool outputErrorMessages);
		static uint32_t CompileShader(uint32_t type, const std::string& source);
		int GetUniformLocation(const std::string& name);
		int GetOrAssignTextureIndex(const std::string& uniform);
	public:
		/* A non empty particleBufferLayout declares the PARTICLES buffer after the material's buffers */
		void Create(const Material& material, Buffer::Layout vertexBufferLayout, Buffer::Layout particleBufferLayout = 0u);

		void CreateComputeFromFile(const std::string& computeShaderPath);

		void Delete();
		GlShader() = default;
		~GlShader() = default;

		inline bool Initialized() { return gl_id != -1; };
		void Bind() const;

		void SetUniformMatrix4fv(const std::string& name, const float* pointer, uint32_t number = 1);
		void SetUniform1fv(const std::string& name, const float* pointer, uint32_t number = 1);
		void SetUniform2fv(const std::string& name, const float* pointer, uint32_t number = 1);
		void SetUniform3fv(const std::string& name, const float* pointer, uint32_t number = 1);
		void SetUniform4fv(const std::string& name, const float* pointer, uint32_t number = 1);
		void SetUniform1iv(const std::string& name, const int32_t* pointer, uint32_t number = 1);
		void SetUniform2iv(const std::string& name, const int32_t* pointer, uint32_t number = 1);
		void SetUniform3iv(const std::string& name, const int32_t* pointer, uint32_t number = 1);
		void SetUniform4iv(const std::string& name, const int32_t* pointer, uint32_t number = 1);
		void SetUniform1uiv(const std::string& name, const uint32_t* pointer, uint32_t number = 1);
		void SetUniform2uiv(const std::string& name, const uint32_t* pointer, uint32_t number = 1);
		void SetUniform3uiv(const std::string& name, const uint32_t* pointer, uint32_t number = 1);
		void SetUniform4uiv(const std::string& name, const uint32_t* pointer, uint32_t number = 1);
		void SetUniform1f(const std::string& name, float value);
		void SetUniform1i(const std::string& name, int32_t value);
		void SetUniform1u(const std::string& name, uint32_t value);
	};
}