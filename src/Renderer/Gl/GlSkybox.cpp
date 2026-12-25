#include "GlSkybox.h"

#include <Components/Camera.h>

bool sf::GlSkybox::generated = false;
uint32_t sf::GlSkybox::gl_VAO;
uint32_t sf::GlSkybox::gl_VBO;
sf::Buffer::Layout sf::GlSkybox::vertexBufferLayout = sf::Buffer::Layout({sf::Buffer::Component::Position});

float sf::GlSkybox::cubeVertices[] = {   
	-1.0f,  1.0f, -1.0f,
	-1.0f, -1.0f, -1.0f,
	 1.0f, -1.0f, -1.0f,
	 1.0f, -1.0f, -1.0f,
	 1.0f,  1.0f, -1.0f,
	-1.0f,  1.0f, -1.0f,

	-1.0f, -1.0f,  1.0f,
	-1.0f, -1.0f, -1.0f,
	-1.0f,  1.0f, -1.0f,
	-1.0f,  1.0f, -1.0f,
	-1.0f,  1.0f,  1.0f,
	-1.0f, -1.0f,  1.0f,

	 1.0f, -1.0f, -1.0f,
	 1.0f, -1.0f,  1.0f,
	 1.0f,  1.0f,  1.0f,
	 1.0f,  1.0f,  1.0f,
	 1.0f,  1.0f, -1.0f,
	 1.0f, -1.0f, -1.0f,

	-1.0f, -1.0f,  1.0f,
	-1.0f,  1.0f,  1.0f,
	 1.0f,  1.0f,  1.0f,
	 1.0f,  1.0f,  1.0f,
	 1.0f, -1.0f,  1.0f,
	-1.0f, -1.0f,  1.0f,

	-1.0f,  1.0f, -1.0f,
	 1.0f,  1.0f, -1.0f,
	 1.0f,  1.0f,  1.0f,
	 1.0f,  1.0f,  1.0f,
	-1.0f,  1.0f,  1.0f,
	-1.0f,  1.0f, -1.0f,

	-1.0f, -1.0f, -1.0f,
	-1.0f, -1.0f,  1.0f,
	 1.0f, -1.0f, -1.0f,
	 1.0f, -1.0f, -1.0f,
	-1.0f, -1.0f,  1.0f,
	 1.0f, -1.0f,  1.0f
};
sf::GlShader sf::GlSkybox::shader;
sf::GlCubemap* sf::GlSkybox::cubemap;

void sf::GlSkybox::SetCubemap(GlCubemap* cubemap)
{
	if (!generated)
	{
		glGenVertexArrays(1, &gl_VAO);
		glGenBuffers(1, &gl_VBO);

		glBindVertexArray(gl_VAO);
		glBindBuffer(GL_ARRAY_BUFFER, gl_VBO);

		glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVertices), &cubeVertices, GL_STATIC_DRAW);

		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), 0);

		glBindVertexArray(0);
		generated = true;
	}

	Material skyboxMat;
	skyboxMat.vertShaderFilePath = "assets/shaders/skybox.vert";
	skyboxMat.fragShaderFilePath = cubemap->IsHDR() ? "assets/shaders/skyboxHdr.frag" : "assets/shaders/skybox.frag";
	shader.Create(skyboxMat, { vertexBufferLayout });

	sf::GlSkybox::cubemap = cubemap;
}

void sf::GlSkybox::SetUseExposure(bool value)
{
	shader.Bind();
	shader.SetUniform1i("useExposure", (int)value);
}

void sf::GlSkybox::SetExposure(float value)
{
	shader.Bind();
	shader.SetUniform1f("exposure", value);
}


void sf::GlSkybox::Draw(const glm::mat4& viewMatrix, const glm::mat4& projectionMatrix)
{
	if (!generated)
		return;

	glDisable(GL_DEPTH_TEST);

	shader.Bind();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

	glm::mat4 fixedViewMat = glm::mat4(glm::mat3(viewMatrix));
	shader.SetUniformMatrix4fv("view", &(fixedViewMat[0][0]));
	shader.SetUniformMatrix4fv("projection", &(projectionMatrix[0][0]));
	glBindVertexArray(gl_VAO);
	cubemap->Bind();
	glDrawArrays(GL_TRIANGLES, 0, 36);
	glBindVertexArray(0);

	glEnable(GL_DEPTH_TEST);
}