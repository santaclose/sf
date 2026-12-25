#include "GlMaterial.h"

#include <iostream>

#include <Renderer/Gl/GlTexture.h>
#include <Renderer/Gl/GlCubemap.h>

void sf::GlMaterial::Create(const Material* material, const ShaderVariant& variant)
{
	this->material = material;
	assert(material != nullptr);
	this->variant = variant;
	assert((material->vertShaderFilePath.length() > 0 || material->meshShaderFilePath.length() > 0) &&
		   (material->fragShaderFilePath.length() > 0));
	shader = new GlShader();
	shader->Create(*material, variant);

	for (const std::pair<std::string, Uniform>& uniformPair : material->uniforms)
	{
		const std::string& name = uniformPair.first;
		const Uniform& unif = uniformPair.second;
		if (SkipsUniform(name))
			continue;
		if (uniformPair.second.dataType == DataType::bitmap && uniformPair.second.data.p != nullptr)
		{
			GlTexture* newTexture = new GlTexture();
			newTexture->CreateFromBitmap(*((Bitmap*)uniformPair.second.data.p));
			textures[uniformPair.second.data.p] = newTexture;
		}
	}

	for (int i = 0; i < material->buffers.size(); i++)
	{
		if (material->buffers[i].pointer == nullptr)
			continue;
		uint32_t newSsbo;
		glGenBuffers(1, &newSsbo);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, newSsbo);
		glBufferData(GL_SHADER_STORAGE_BUFFER, material->buffers[i].size, material->buffers[i].pointer, GL_STATIC_DRAW);
		ssbos[material->buffers[i].pointer] = newSsbo;
	}
}

void sf::GlMaterial::Delete()
{
	if (shader != nullptr)
	{
		shader->Delete();
		delete shader;
	}
	for (const std::pair<const void*, GlTexture*>& tx : textures)
	{
		tx.second->Delete();
		delete tx.second;
	}
	for (const std::pair<const void*, uint32_t>& ssbo : ssbos)
	{
		glDeleteBuffers(1, &ssbo.second);
	}
}

bool sf::GlMaterial::SkipsUniform(const std::string& name) const
{
	return variant.part != Renderer::ShaderPart::Full && !shader->HasUniform(name);
}

void sf::GlMaterial::BindUniform(const std::string& name, const Uniform& unif)
{
	int uniformTextureIndex;
	GlTexture* texture = nullptr;
	switch (unif.dataType)
	{
	case DataType::bitmap:
		uniformTextureIndex = shader->GetOrAssignTextureIndex(name);
		if (textures.find(unif.data.p) != textures.end())
			texture = (GlTexture*) textures[unif.data.p];
		else if (unif.data.p != nullptr)
		{
			/* Creating it unbinds what's in the active unit, which can be one of the textures already bound for this draw */
			glActiveTexture(GL_TEXTURE0 + uniformTextureIndex);
			GlTexture* newTexture = new GlTexture();
			newTexture->CreateFromBitmap(*((Bitmap*)unif.data.p));
			textures[unif.data.p] = newTexture;
			texture = newTexture;
		}
		if (unif.data.p == nullptr) // clear uniform if not provided
		{
			glActiveTexture(GL_TEXTURE0 + uniformTextureIndex);
			if (texture != nullptr)
				glBindTexture(texture->GetTarget(), 0);
			shader->SetUniform1i(name, uniformTextureIndex);
		}
		else
		{
			texture->Bind(uniformTextureIndex);
			shader->SetUniform1i(name, uniformTextureIndex);
		}
		break;
	case DataType::cubemap:
		uniformTextureIndex = shader->GetOrAssignTextureIndex(name);
		if (unif.data.p == nullptr) // clear uniform if not provided
		{
			glActiveTexture(GL_TEXTURE0 + uniformTextureIndex);
			glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
			shader->SetUniform1i(name, uniformTextureIndex);
		}
		else
		{
			GlCubemap* cubemap = (GlCubemap*)textures[unif.data.p];
			cubemap->Bind(uniformTextureIndex);
			shader->SetUniform1i(name, uniformTextureIndex);
		}
		break;
	case DataType::f32:
		shader->SetUniform1f(name, unif.data.f32);
		break;
	case DataType::i32:
		shader->SetUniform1i(name, unif.data.i32);
		break;
	case DataType::b:
	case DataType::u32:
		shader->SetUniform1u(name, unif.data.u32);
		break;
	case DataType::vec2f32:
		if (unif.data.p != nullptr)
			shader->SetUniform2fv(name, (float*)unif.data.p);
		break;
	case DataType::vec3f32:
		if (unif.data.p != nullptr)
			shader->SetUniform3fv(name, (float*)unif.data.p);
		break;
	case DataType::vec4f32:
		if (unif.data.p != nullptr)
			shader->SetUniform4fv(name, (float*)unif.data.p);
		break;
	case DataType::vec2i32:
		if (unif.data.p != nullptr)
			shader->SetUniform2iv(name, (int32_t*)unif.data.p);
		break;
	case DataType::vec3i32:
		if (unif.data.p != nullptr)
			shader->SetUniform3iv(name, (int32_t*)unif.data.p);
		break;
	case DataType::vec4i32:
		if (unif.data.p != nullptr)
			shader->SetUniform4iv(name, (int32_t*)unif.data.p);
		break;
	case DataType::vec2u32:
		if (unif.data.p != nullptr)
			shader->SetUniform2uiv(name, (uint32_t*)unif.data.p);
		break;
	case DataType::vec3u32:
		if (unif.data.p != nullptr)
			shader->SetUniform3uiv(name, (uint32_t*)unif.data.p);
		break;
	case DataType::vec4u32:
		if (unif.data.p != nullptr)
			shader->SetUniform4uiv(name, (uint32_t*)unif.data.p);
		break;
	default:
		assert(!"Data type not handled");
		break;
	}
}

void sf::GlMaterial::Bind(const std::vector<void*>& rendererUniformVector, const std::unordered_map<std::string, UniformData>* uniformOverrides,
	const std::unordered_map<std::string, Uniform>* impostorUniforms)
{
	const Material& pipelineMaterial = GetPipelineMaterial(*material, variant.part);
	if (pipelineMaterial.usesAlphaToCoverage)
		glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
	else
		glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);

	if (pipelineMaterial.isDoubleSided)
		glDisable(GL_CULL_FACE);
	else
		glEnable(GL_CULL_FACE);

	switch (pipelineMaterial.drawMode)
	{
	case MaterialDrawMode::Fill:
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		break;
	case MaterialDrawMode::Lines:
		glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
		break;
	default:
		assert(!"Invalid draw mode");
		break;
	}

	switch (pipelineMaterial.blendMode)
	{
	case MaterialBlendMode::None:
		glDisable(GL_BLEND);
		break;
	case MaterialBlendMode::Alpha:
		glEnable(GL_BLEND);
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
		break;
	case MaterialBlendMode::Multiply:
		glEnable(GL_BLEND);
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ONE, GL_ONE);
		break;
	case MaterialBlendMode::Add:
		glEnable(GL_BLEND);
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
		break;
	default:
		assert(!"Invalid blend mode");
		break;
	}

	shader->Bind();

	for (const std::pair<const std::string, Uniform>& uniformPair : material->uniforms)
	{
		const std::string& name = uniformPair.first;
		Uniform unif = uniformPair.second;
		if (SkipsUniform(name) || (impostorUniforms != nullptr && impostorUniforms->find(name) != impostorUniforms->end()))
			continue;
		if (uniformOverrides != nullptr && uniformOverrides->find(name) != uniformOverrides->end())
			unif.data = uniformOverrides->at(name);
		BindUniform(name, unif);
	}
	if (impostorUniforms != nullptr)
		for (const std::pair<const std::string, Uniform>& uniformPair : *impostorUniforms)
			BindUniform(uniformPair.first, uniformPair.second);

	for (const std::pair<std::string, RendererUniform>& uniformPair : material->rendererUniforms)
	{
		if (SkipsUniform(uniformPair.first))
			continue;
		int uniformTextureIndex;
		GlTexture* texture;
		switch (uniformPair.second.dataType)
		{
		case DataType::bitmap:
			uniformTextureIndex = shader->GetOrAssignTextureIndex(uniformPair.first);
			texture = (GlTexture*)rendererUniformVector[(uint32_t)uniformPair.second.data];
			if (rendererUniformVector[(uint32_t)uniformPair.second.data] == nullptr) // clear uniform if not provided
			{
				glActiveTexture(GL_TEXTURE0 + uniformTextureIndex);
				glBindTexture(texture->GetTarget(), 0);
				shader->SetUniform1i(uniformPair.first, uniformTextureIndex);
			}
			else
			{
				texture->Bind(uniformTextureIndex);
				shader->SetUniform1i(uniformPair.first, uniformTextureIndex);
			}
			break;
		case DataType::cubemap:
			uniformTextureIndex = shader->GetOrAssignTextureIndex(uniformPair.first);
			if (rendererUniformVector[(uint32_t)uniformPair.second.data] == nullptr) // clear uniform if not provided
			{
				glActiveTexture(GL_TEXTURE0 + uniformTextureIndex);
				glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
				shader->SetUniform1i(uniformPair.first, uniformTextureIndex);
			}
			else
			{
				GlCubemap* cubemap = (GlCubemap*)rendererUniformVector[(uint32_t)uniformPair.second.data];
				cubemap->Bind(uniformTextureIndex);
				shader->SetUniform1i(uniformPair.first, uniformTextureIndex);
			}
			break;
		default:
			assert(!"Data type not handled");
			break;
		}
	}

	for (int i = 0; i < material->buffers.size(); i++)
	{
		if (material->buffers[i].pointer == nullptr)
			continue;
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, ssbos[material->buffers[i].pointer]);
	}
}

void sf::GlMaterial::InvalidateBitmap(const Bitmap& bitmap)
{
	std::unordered_map<const void*, GlTexture*>::iterator it = textures.find(&bitmap);
	if (it == textures.end())
		return;
	it->second->Delete();
	delete it->second;
	textures.erase(it);
}

void sf::GlMaterial::UpdateBufferData(uint32_t bufferIndex, uint32_t location, uint32_t size)
{
	assert(bufferIndex < material->buffers.size());
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbos[material->buffers[bufferIndex].pointer]);
	if (location != ~0)
		glBufferSubData(GL_SHADER_STORAGE_BUFFER, location, size, (uint8_t*) material->buffers[bufferIndex].pointer + location);
	else
		glBufferData(GL_SHADER_STORAGE_BUFFER, material->buffers[bufferIndex].size, material->buffers[bufferIndex].pointer, GL_STATIC_DRAW);
}