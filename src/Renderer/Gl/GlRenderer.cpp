#include <Renderer/Renderer.h>
#include <Renderer/FrustumCulling.h>

#include <algorithm>
#include <assert.h>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <glad/glad.h>

#include <Components/Camera.h>
#include <Components/Collider.h>

#include <Material.h>
#include <Defaults.h>
#include <Impostor.h>
#include <Bitmap.h>

#include <Renderer/Gl/GlSkybox.h>
#include <Renderer/Gl/GlIbl.h>
#include <Renderer/Gl/GlMaterial.h>
#include <Renderer/Gl/GlVector.h>

namespace sf::Renderer
{
	Stats stats;

	glm::uvec2 currentViewportSize;
	std::vector<RenderTarget> renderTargets;
	uint32_t boundRenderTargetId = 0;

	Buffer::Layout positionUvVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::UV
	});
	Buffer::Layout positionColorVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::Color
	});

	struct MeshGpuData
	{
		uint32_t gl_vertexBuffer;
		uint32_t gl_indexBuffer;
		uint32_t gl_vao;
	};

	struct ParticleSystemData
	{
		float emissionTimer = 0.0f;
		float cycleCurrentTime = 0.0f;
		uint32_t currentParticle = 0;
		uint32_t particlesToWaitFor = 0;
		bool emitRequested = false; // emit can be true in frames between emissions
		std::vector<uint8_t> particles; // laid out as ParticleSystem::particleBufferLayout
		/* What the system last drew with, so invalidating either of them also drops this */
		const Material* material = nullptr;
		const MeshData* meshData = nullptr;
		uint32_t gl_ssbo;
	};

	struct SpriteQuad
	{
		uint32_t gl_vertexBuffer;
		uint32_t gl_indexBuffer;
		uint32_t gl_vao;
		glm::vec2 vertices[8];
		uint32_t indices[6];
	};
	SpriteQuad spriteQuad;
	std::unordered_map<const sf::Bitmap*, GlTexture> spriteTextures;
	GlShader spriteShader;

	/* One world space quad rewritten for every bitmap billboard */
	struct BillboardQuad
	{
		uint32_t gl_vertexBuffer;
		uint32_t gl_indexBuffer;
		uint32_t gl_vao;
	};
	BillboardQuad billboardQuad;
	std::unordered_map<const sf::Bitmap*, GlTexture> billboardTextures; // with mipmaps, unlike spriteTextures
	GlShader billboardShader;

	struct SharedGpuData
	{
		glm::mat4 modelMatrix;
		glm::mat4 cameraMatrix;
		glm::vec3 cameraPosition;
		glm::vec2 renderTargetSize;
	};
	uint32_t sharedGpuData_gl_ubo;
	SharedGpuData sharedGpuData;
	glm::vec3 cameraRight, cameraUp, cameraForward;
	float cameraProjectionScaleY = 1.0f;
	bool cameraIsPerspective = true;

	std::unordered_map<const SkeletonData*, uint32_t> skeletonSsbos;
	std::unordered_map<const MeshData*, MeshGpuData> meshGpuData;
	std::unordered_map<uint32_t, ParticleSystemData> particleSystemData; // by ParticleSystem::id
	std::unordered_map<const Material*, std::unordered_map<uint32_t, GlMaterial*>> materials;

	struct EnvironmentData
	{
		GlTexture envTexture;
		GlCubemap envCubemap;
		GlCubemap irradianceCubemap;
		GlCubemap prefilterCubemap;
		GlTexture lookupTexture;
	};
	std::vector<void*> rendererUniformVector;
	EnvironmentData environmentData;
	uint32_t environment_gl_ubo;

	Debug::Config debugConfig;
	Material lineMaterial;
	uint32_t debugLines_gl_vao = ~0U;
	uint32_t debugLines_gl_vbo = ~0U;

	bool IsBillboardVisible(const glm::vec3& center, float size)
	{
		Sphere boundingSphere;
		boundingSphere.center = center;
		boundingSphere.radius = size;
		return FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition);
	}

	float GetCameraDepth(const glm::vec3& point)
	{
		return glm::dot(point - sharedGpuData.cameraPosition, cameraForward);
	}

	float GetPixelsPerWorldUnit(const glm::vec3& point)
	{
		float pixelsPerUnit = cameraProjectionScaleY * 0.5f * (float) currentViewportSize.y;
		return cameraIsPerspective ? pixelsPerUnit / glm::max(GetCameraDepth(point), 1e-4f) : pixelsPerUnit;
	}

	void GetRenderTargetRect(const RenderTarget& renderTarget, glm::uvec2& topLeft, glm::uvec2& bottomRight)
	{
		topLeft = glm::uvec2(
			renderTarget.framebuffer.size->x * renderTarget.topLeftOrigin.x + renderTarget.topLeftOffset.x,
			renderTarget.framebuffer.size->y * renderTarget.topLeftOrigin.y + renderTarget.topLeftOffset.y);
		bottomRight = glm::uvec2(
			renderTarget.framebuffer.size->x * renderTarget.bottomRightOrigin.x + renderTarget.bottomRightOffset.x,
			renderTarget.framebuffer.size->y * renderTarget.bottomRightOrigin.y + renderTarget.bottomRightOffset.y);
	}

	uint64_t GetRenderTargetArea(const RenderTarget& renderTarget)
	{
		glm::uvec2 topLeft, bottomRight;
		GetRenderTargetRect(renderTarget, topLeft, bottomRight);
		return (uint64_t) (bottomRight.x - topLeft.x) * (bottomRight.y - topLeft.y);
	}

	/* Sets the stencil to 1 where the render targets inside renderTargetId are and enables the stencil test,
	so the cameras drawing to renderTargetId leave them untouched */
	void MaskContainedRenderTargets(uint32_t renderTargetId)
	{
		glDisable(GL_STENCIL_TEST);
		const RenderTarget& renderTarget = renderTargets[renderTargetId];
		if (!renderTarget.framebuffer.hasDepth)
			return;
		glm::uvec2 topLeft, bottomRight;
		GetRenderTargetRect(renderTarget, topLeft, bottomRight);

		bool anyMasked = false;
		glEnable(GL_SCISSOR_TEST);
		glStencilMask(0xFF);
		for (uint32_t i = 0; i < renderTargets.size(); i++)
		{
			if (i == renderTargetId || renderTargets[i].framebuffer.id[0] != renderTarget.framebuffer.id[0])
				continue;
			glm::uvec2 innerTopLeft, innerBottomRight;
			GetRenderTargetRect(renderTargets[i], innerTopLeft, innerBottomRight);
			bool contained = glm::all(glm::greaterThanEqual(innerTopLeft, topLeft)) && glm::all(glm::lessThanEqual(innerBottomRight, bottomRight));
			bool sameRect = innerTopLeft == topLeft && innerBottomRight == bottomRight;
			bool empty = glm::any(glm::equal(innerTopLeft, innerBottomRight));
			if (!contained || sameRect || empty)
				continue;

			/* The scissor set by BindRenderTarget limits the clears to each render target */
			if (!anyMasked)
			{
				glClearStencil(0);
				glClear(GL_STENCIL_BUFFER_BIT);
			}
			anyMasked = true;
			BindRenderTarget(i);
			glClearStencil(1);
			glClear(GL_STENCIL_BUFFER_BIT);
		}
		glClearStencil(0);
		glDisable(GL_SCISSOR_TEST);
		if (!anyMasked)
			return;
		BindRenderTarget(renderTargetId);
		/* Only draws where the stencil is 0, without changing it */
		glEnable(GL_STENCIL_TEST);
		glStencilFunc(GL_EQUAL, 0, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	}

	uint32_t boundFramebuffer = 0;
	void BindFramebufferForDraw(const Framebuffer& framebuffer)
	{
		if (*framebuffer.id == boundFramebuffer)
			return;
		boundFramebuffer = *framebuffer.id;
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, boundFramebuffer);
	}

	void TransferVertexData(const sf::MeshData* mesh)
	{
		glBindBuffer(GL_ARRAY_BUFFER, meshGpuData[mesh].gl_vertexBuffer);
		glBufferData(GL_ARRAY_BUFFER, mesh->vertexCount * mesh->vertexBufferLayout.GetSize(), mesh->vertexBuffer, GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshGpuData[mesh].gl_indexBuffer);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh->indexCount * sizeof(uint32_t), mesh->indexBuffer, GL_STATIC_DRAW);
	}

	void CreateMeshGpuData(const sf::MeshData* mesh)
	{
		meshGpuData[mesh] = MeshGpuData();
		glGenVertexArrays(1, &meshGpuData[mesh].gl_vao);
		glGenBuffers(1, &meshGpuData[mesh].gl_vertexBuffer);
		glGenBuffers(1, &meshGpuData[mesh].gl_indexBuffer);

		glBindVertexArray(meshGpuData[mesh].gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, meshGpuData[mesh].gl_vertexBuffer);

		// update vertices
		glBufferData(GL_ARRAY_BUFFER, mesh->vertexCount * mesh->vertexBufferLayout.GetSize(), mesh->vertexBuffer, GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshGpuData[mesh].gl_indexBuffer);
		// update indices to draw
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh->indexCount * sizeof(uint32_t), mesh->indexBuffer, GL_STATIC_DRAW);

		int i = 0;
		const Buffer::LayoutInfo& layout =  mesh->vertexBufferLayout.GetInfo();
		for (const auto& [component, componentInfo] : layout.components)
		{
			glEnableVertexAttribArray(i);
			switch (componentInfo.dataType)
			{
				case DataType::f32:
					glVertexAttribPointer(i, 1, GL_FLOAT, GL_FALSE, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				case DataType::vec2f32:
					glVertexAttribPointer(i, 2, GL_FLOAT, GL_FALSE, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				case DataType::vec3f32:
					glVertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				case DataType::vec4f32:
					glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				case DataType::vec4u8:
					glVertexAttribPointer(i, 4, GL_UNSIGNED_BYTE, GL_FALSE, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				case DataType::vec4u16:
					glVertexAttribIPointer(i, 4, GL_UNSIGNED_SHORT, mesh->vertexBufferLayout.GetSize(), (void*)(uint64_t) componentInfo.byteOffset);
					break;
				default:
					std::cout << "[Renderer] Vertex attribute skipped" << std::endl;
					assert(false);
					break;
			}
			i++;
		}

		TransferVertexData(mesh);
		glBindVertexArray(0);
	}

	void CreateSpriteGpuData()
	{
		Material spriteMat;
		spriteMat.vertShaderFilePath = "assets/shaders/sprite.vert";
		spriteMat.fragShaderFilePath = "assets/shaders/sprite.frag";
		spriteShader.Create(spriteMat, positionUvVertexLayout);

		// quad uvs and indices won't change
		spriteQuad.vertices[1] = { 0.0f, 0.0f };
		spriteQuad.vertices[3] = { 0.0f, 1.0f };
		spriteQuad.vertices[5] = { 1.0f, 1.0f };
		spriteQuad.vertices[7] = { 1.0f, 0.0f };

		spriteQuad.indices[0] = 0;
		spriteQuad.indices[1] = 1;
		spriteQuad.indices[2] = 2;
		spriteQuad.indices[3] = 2;
		spriteQuad.indices[4] = 3;
		spriteQuad.indices[5] = 0;

		glGenVertexArrays(1, &spriteQuad.gl_vao);
		glGenBuffers(1, &spriteQuad.gl_vertexBuffer);
		glGenBuffers(1, &spriteQuad.gl_indexBuffer);

		glBindVertexArray(spriteQuad.gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, spriteQuad.gl_vertexBuffer);

		// update vertices
		glBufferData(GL_ARRAY_BUFFER, sizeof(glm::vec2) * 2 * 4, spriteQuad.vertices, GL_DYNAMIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, spriteQuad.gl_indexBuffer);
		// update indices to draw
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint32_t) * 6, spriteQuad.indices, GL_DYNAMIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2) * 2, (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2) * 2, (void*)sizeof(glm::vec2));

		glBindVertexArray(0);
	}

	void CreateBillboardGpuData()
	{
		Material billboardMat;
		billboardMat.vertShaderFilePath = "assets/shaders/billboard.vert";
		billboardMat.fragShaderFilePath = "assets/shaders/sprite.frag";
		billboardShader.Create(billboardMat, positionUvVertexLayout);

		const uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
		glGenVertexArrays(1, &billboardQuad.gl_vao);
		glGenBuffers(1, &billboardQuad.gl_vertexBuffer);
		glGenBuffers(1, &billboardQuad.gl_indexBuffer);

		glBindVertexArray(billboardQuad.gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, billboardQuad.gl_vertexBuffer);
		glBufferData(GL_ARRAY_BUFFER, 4 * positionUvVertexLayout.GetSize(), nullptr, GL_DYNAMIC_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, billboardQuad.gl_indexBuffer);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, positionUvVertexLayout.GetSize(),
			(void*)(uint64_t) positionUvVertexLayout.GetComponentInfo(Buffer::Component::Position)->byteOffset);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, positionUvVertexLayout.GetSize(),
			(void*)(uint64_t) positionUvVertexLayout.GetComponentInfo(Buffer::Component::UV)->byteOffset);

		glBindVertexArray(0);
	}

	/* Erases the particle systems that last drew with this material or mesh, either can be null */
	void EraseParticleSystems(const Material* material, const MeshData* meshData)
	{
		std::unordered_map<uint32_t, ParticleSystemData>::iterator it = particleSystemData.begin();
		while (it != particleSystemData.end())
		{
			bool usesMaterial = material != nullptr && it->second.material == material;
			bool usesMeshData = meshData != nullptr && it->second.meshData == meshData;
			if (!usesMaterial && !usesMeshData)
			{
				it++;
				continue;
			}
			glDeleteBuffers(1, &it->second.gl_ssbo);
			it = particleSystemData.erase(it);
		}
	}

	/* A particle buffer layout changes the shader, so it is part of the key */
	GlMaterial* GetOrCreateMaterial(const Material* material, Buffer::Layout vertexBufferLayout, Buffer::Layout particleBufferLayout = 0u)
	{
		assert(material != nullptr);

		/* vertexBufferLayout can be null if using mesh shading */
		/* Component::MAX <= 16, so each layout fits in 16 bits */
		uint32_t secondKey = vertexBufferLayout.GetBitmask() | (particleBufferLayout.GetBitmask() << 16);

		if (materials.find(material) != materials.end() && materials[material].find(secondKey) != materials[material].end())
			return materials[material][secondKey];

		GlMaterial* newMaterial = new GlMaterial();
		newMaterial->Create(material, vertexBufferLayout, particleBufferLayout);
		materials[material][secondKey] = newMaterial;
		return newMaterial;
	}

	/* Sets the camera part of SharedGpuData and the billboard vectors for the current viewport */
	void SetCameraMatrices(const Camera& camera, const Transform& cameraTransform, glm::mat4& outView, glm::mat4& outProjection)
	{
		float aspectRatio = (float) currentViewportSize.x / (float) currentViewportSize.y;
		if (camera.perspective)
		{
			if (aspectRatio == aspectRatio) // only if aspectRatio is not nan, it is nan when fullscreen and not visible
				outProjection = glm::perspective(
					camera.fieldOfView,
					aspectRatio,
					camera.nearClippingPlane,
					camera.farClippingPlane);
		}
		else
		{
			if (aspectRatio >= 1.0)
				outProjection = glm::ortho(
					-aspectRatio / 2.0f * camera.orthographicScale,
					aspectRatio / 2.0f * camera.orthographicScale,
					-0.5f * camera.orthographicScale,
					0.5f * camera.orthographicScale,
					camera.nearClippingPlane,
					camera.farClippingPlane);
			else
				outProjection = glm::ortho(
					-0.5f * camera.orthographicScale,
					0.5f * camera.orthographicScale,
					-1.0f / aspectRatio / 2.0f * camera.orthographicScale,
					1.0f / aspectRatio / 2.0f * camera.orthographicScale,
					camera.nearClippingPlane,
					camera.farClippingPlane);
		}

		outView = (glm::mat4)glm::conjugate(cameraTransform.rotation);
		outView = glm::translate(outView, -cameraTransform.position);

		sharedGpuData.cameraMatrix = outProjection * outView;
		sharedGpuData.cameraPosition = cameraTransform.position;

		cameraRight = cameraTransform.Right();
		cameraUp = cameraTransform.Up();
		cameraForward = cameraTransform.Forward();
		cameraProjectionScaleY = outProjection[1][1];
		cameraIsPerspective = camera.perspective;
	}

	struct BakeTarget
	{
		uint32_t gl_framebuffer;
		uint32_t gl_color; // renderbuffer
		uint32_t gl_depth; // renderbuffer
		/* Single sampled copy the samples are resolved into to read them */
		uint32_t gl_resolveFramebuffer;
		uint32_t gl_resolveColor; // renderbuffer
		glm::uvec2 size;
	};
	std::unordered_map<uint32_t, BakeTarget> bakeTargets;
	uint32_t nextBakeTargetId = 0;

	BakeTarget& BindBakeTarget(uint32_t bakeTargetId)
	{
		std::unordered_map<uint32_t, BakeTarget>::iterator it = bakeTargets.find(bakeTargetId);
		assert(it != bakeTargets.end());
		/* Through BindFramebufferForDraw so it knows the window framebuffer has to be bound again after */
		Framebuffer framebuffer = { &it->second.gl_framebuffer, &it->second.size, true };
		BindFramebufferForDraw(framebuffer);
		return it->second;
	}

	/* Impostor LODs draw a camera facing quad. Each LOD group's impostor is baked the first time one of them is drawn, from
	the mesh being drawn so it has its materials, and the material drawing it has uniforms pointing into the entry */
	struct ImpostorDrawData
	{
		Impostor impostor;
		Material material;
		glm::vec3 boundingSphereCenter;
	};
	std::unordered_map<const LODGroup*, ImpostorDrawData> impostorDrawData;

	Material& GetImpostorMaterial(const Mesh& mesh)
	{
		std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator it = impostorDrawData.find(mesh.lodGroup);
		if (it != impostorDrawData.end())
			return it->second.material;
		ImpostorDrawData& drawData = impostorDrawData[mesh.lodGroup];
		printf("[Renderer] Baking impostor for LOD group %p\n", mesh.lodGroup);
		/* The bake binds its own framebuffer and viewport, the frame's are put back */
		uint32_t frameFramebuffer = boundFramebuffer;
		GLint frameViewport[4];
		glGetIntegerv(GL_VIEWPORT, frameViewport);
		drawData.impostor.Bake(mesh);
		boundFramebuffer = frameFramebuffer;
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frameFramebuffer);
		glViewport(frameViewport[0], frameViewport[1], frameViewport[2], frameViewport[3]);
		/* The bake framed the source mesh's bounding sphere */
		const Sphere& boundingSphere = mesh.GetBoundingSphere();
		drawData.boundingSphereCenter = boundingSphere.center;
		drawData.impostor.SetUpMaterial(drawData.material, &drawData.boundingSphereCenter, boundingSphere.radius);
		return drawData.material;
	}

	void DrawImpostor(const Mesh& mesh, const Transform& transform)
	{
		const MeshData& quad = Defaults::MeshDataPlane();
		GlMaterial* material = GetOrCreateMaterial(&GetImpostorMaterial(mesh), quad.vertexBufferLayout);
		if (meshGpuData.find(&quad) == meshGpuData.end())
			CreateMeshGpuData(&quad);

		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
		glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SharedGpuData, modelMatrix), sizeof(sharedGpuData.modelMatrix), &sharedGpuData.modelMatrix);

		material->Bind(rendererUniformVector);
		glBindVertexArray(meshGpuData[&quad].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glDrawElements(GL_TRIANGLES, quad.indexCount, GL_UNSIGNED_INT, (void*) 0);
	}


	void DrawDebugLines()
	{
		const std::vector<Debug::LineVertex>& lines = Debug::GetLines();
		if (lines.size() == 0)
			return;
		if (lineMaterial.vertShaderFilePath.empty())
		{
			lineMaterial.vertShaderFilePath = "assets/shaders/drawLines.vert";
			lineMaterial.fragShaderFilePath = "assets/shaders/drawLines.frag";
			lineMaterial.isDoubleSided = true;
		}
		GlMaterial* material = GetOrCreateMaterial(&lineMaterial, positionColorVertexLayout);

		if (debugLines_gl_vao == ~0U)
		{
			glGenVertexArrays(1, &debugLines_gl_vao);
			glGenBuffers(1, &debugLines_gl_vbo);

			glBindVertexArray(debugLines_gl_vao);
			glBindBuffer(GL_ARRAY_BUFFER, debugLines_gl_vbo);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Debug::LineVertex), (void*)offsetof(Debug::LineVertex, pos));
			glEnableVertexAttribArray(1);
			glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Debug::LineVertex), (void*)offsetof(Debug::LineVertex, color));
		}

		glDisable(GL_DEPTH_TEST);
		material->Bind(rendererUniformVector);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);

		glBindVertexArray(debugLines_gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, debugLines_gl_vbo);
		glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(Debug::LineVertex), lines.data(), GL_DYNAMIC_DRAW);
		glDrawArrays(GL_LINES, 0, (GLsizei) lines.size());

		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glEnable(GL_DEPTH_TEST);
	}

#ifdef SF_DEBUG
	void APIENTRY glDebugOutput(GLenum source,
		GLenum type,
		uint32_t id,
		GLenum severity,
		GLsizei length,
		const char* message,
		const void* userParam)
	{
		// ignore non-significant error/warning codes
		if (id == 131169 || id == 131185 || id == 131218 || id == 131204) return;

		std::cout << "---------------" << std::endl;
		std::cout << "Debug message (" << id << "): " << message << std::endl;

		switch (source)
		{
		case GL_DEBUG_SOURCE_API:             std::cout << "Source: API"; break;
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   std::cout << "Source: Window System"; break;
		case GL_DEBUG_SOURCE_SHADER_COMPILER: std::cout << "Source: Shader Compiler"; break;
		case GL_DEBUG_SOURCE_THIRD_PARTY:     std::cout << "Source: Third Party"; break;
		case GL_DEBUG_SOURCE_APPLICATION:     std::cout << "Source: Application"; break;
		case GL_DEBUG_SOURCE_OTHER:           std::cout << "Source: Other"; break;
		} std::cout << std::endl;

		switch (type)
		{
		case GL_DEBUG_TYPE_ERROR:               std::cout << "Type: Error"; break;
		case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: std::cout << "Type: Deprecated Behaviour"; break;
		case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:  std::cout << "Type: Undefined Behaviour"; break;
		case GL_DEBUG_TYPE_PORTABILITY:         std::cout << "Type: Portability"; break;
		case GL_DEBUG_TYPE_PERFORMANCE:         std::cout << "Type: Performance"; break;
		case GL_DEBUG_TYPE_MARKER:              std::cout << "Type: Marker"; break;
		case GL_DEBUG_TYPE_PUSH_GROUP:          std::cout << "Type: Push Group"; break;
		case GL_DEBUG_TYPE_POP_GROUP:           std::cout << "Type: Pop Group"; break;
		case GL_DEBUG_TYPE_OTHER:               std::cout << "Type: Other"; break;
		} std::cout << std::endl;

		switch (severity)
		{
		case GL_DEBUG_SEVERITY_HIGH:         std::cout << "Severity: high"; break;
		case GL_DEBUG_SEVERITY_MEDIUM:       std::cout << "Severity: medium"; break;
		case GL_DEBUG_SEVERITY_LOW:          std::cout << "Severity: low"; break;
		case GL_DEBUG_SEVERITY_NOTIFICATION: std::cout << "Severity: notification"; break;
		} std::cout << std::endl;
		std::cout << std::endl;
	}
#endif
}

std::vector<sf::Renderer::RenderTarget>& sf::Renderer::GetRenderTargets()
{
	return renderTargets;
}

bool sf::Renderer::Initialize(const Window& window, const Game::InitData& gameInitData)
{
	renderTargets.clear();
	RenderTarget windowRenderTarget;
	windowRenderTarget.framebuffer = window.GetFramebufferToDraw();
	windowRenderTarget.topLeftOrigin = glm::vec2(0.0f, 0.0f);
	windowRenderTarget.topLeftOffset = glm::ivec2(0u, 0u);
	windowRenderTarget.bottomRightOrigin = glm::vec2(1.0f, 1.0f);
	windowRenderTarget.bottomRightOffset = glm::ivec2(0u, 0u);
	windowRenderTarget.clearColor = gameInitData.clearColor;
	renderTargets.push_back(windowRenderTarget);

	materials.clear();
	materials.reserve(32);

	if (!gladLoadGLLoader((GLADloadproc) window.GetOpenGlFunctionAddress()))
	{
		std::cout << "[Renderer] Failed to initialize OpenGL context (GLAD)" << std::endl;
		return false;
	}

#ifdef SF_DEBUG
	int flags;
	glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
	if (flags & GL_CONTEXT_FLAG_DEBUG_BIT)
	{
		glEnable(GL_DEBUG_OUTPUT);
		glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
		glDebugMessageCallback(glDebugOutput, nullptr);
		glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);
	}
#endif

	// Get GPU info and supported OpenGL version
	std::cout << "[Renderer] Renderer: " << glGetString(GL_RENDERER) << std::endl;
	std::cout << "[Renderer] OpenGL version supported " << glGetString(GL_VERSION) << std::endl;

	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glCullFace(GL_BACK);

	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);

	glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

	glGenBuffers(1, &sharedGpuData_gl_ubo);

	rendererUniformVector.resize(3);
	rendererUniformVector[(uint32_t)RendererUniformData::BrdfLUT] = &environmentData.lookupTexture;
	rendererUniformVector[(uint32_t)RendererUniformData::PrefilterMap] = &environmentData.prefilterCubemap;
	rendererUniformVector[(uint32_t)RendererUniformData::IrradianceMap] = &environmentData.irradianceCubemap;

	return true;
}

void sf::Renderer::BindRenderTarget(uint32_t renderTargetId)
{
	assert(renderTargetId < renderTargets.size());
	RenderTarget& renderTarget = renderTargets[renderTargetId];
	glm::uvec2 viewportTopLeft, viewportBottomRight;
	GetRenderTargetRect(renderTarget, viewportTopLeft, viewportBottomRight);
	currentViewportSize = glm::uvec2(viewportBottomRight.x - viewportTopLeft.x, viewportBottomRight.y - viewportTopLeft.y);
	sharedGpuData.renderTargetSize = glm::vec2((float) currentViewportSize.x, (float) currentViewportSize.y);
	glViewport(viewportTopLeft.x, viewportTopLeft.y, currentViewportSize.x, currentViewportSize.y);
	glScissor(viewportTopLeft.x, viewportTopLeft.y, currentViewportSize.x, currentViewportSize.y);
	boundRenderTargetId = renderTargetId;
}

void sf::Renderer::Clear(bool clearDepth)
{
	RenderTarget& renderTarget = renderTargets[boundRenderTargetId];
	glEnable(GL_SCISSOR_TEST);
	glClearColor(renderTarget.clearColor.r, renderTarget.clearColor.g, renderTarget.clearColor.b, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | (clearDepth ? GL_DEPTH_BUFFER_BIT : 0));
	glDisable(GL_SCISSOR_TEST);
}

void sf::Renderer::BindCamera(const Camera& camera, const Transform& cameraTransform)
{
	float aspectRatio = (float) currentViewportSize.x / (float) currentViewportSize.y;

	FrustumCulling::ComputePlaneNormals(aspectRatio, camera, cameraTransform);

	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);

	GlSkybox::Draw(cameraView, cameraProjection);
}

sf::Renderer::Stats sf::Renderer::FrameEnd()
{
	Debug::FrameEnd();
	Stats toReturn = stats;
	stats = Stats();
	return toReturn;
}

void sf::Renderer::BeginBake()
{
}

void sf::Renderer::EndBake()
{
}

uint32_t sf::Renderer::CreateBakeTarget(const glm::uvec2& size, uint32_t sampleCount)
{
	BakeTarget bakeTarget;
	bakeTarget.size = size;

	glCreateFramebuffers(1, &bakeTarget.gl_framebuffer);
	glCreateRenderbuffers(1, &bakeTarget.gl_color);
	glNamedRenderbufferStorageMultisample(bakeTarget.gl_color, sampleCount, GL_RGBA8, size.x, size.y);
	glNamedFramebufferRenderbuffer(bakeTarget.gl_framebuffer, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, bakeTarget.gl_color);
	glCreateRenderbuffers(1, &bakeTarget.gl_depth);
	glNamedRenderbufferStorageMultisample(bakeTarget.gl_depth, sampleCount, GL_DEPTH24_STENCIL8, size.x, size.y);
	glNamedFramebufferRenderbuffer(bakeTarget.gl_framebuffer, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, bakeTarget.gl_depth);

	glCreateFramebuffers(1, &bakeTarget.gl_resolveFramebuffer);
	glCreateRenderbuffers(1, &bakeTarget.gl_resolveColor);
	glNamedRenderbufferStorage(bakeTarget.gl_resolveColor, GL_RGBA8, size.x, size.y);
	glNamedFramebufferRenderbuffer(bakeTarget.gl_resolveFramebuffer, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, bakeTarget.gl_resolveColor);

	if (glCheckNamedFramebufferStatus(bakeTarget.gl_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
		glCheckNamedFramebufferStatus(bakeTarget.gl_resolveFramebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		std::cout << "[Renderer] Error creating bake target with width " << size.x << " and height " << size.y << std::endl;

	uint32_t bakeTargetId = nextBakeTargetId++;
	bakeTargets[bakeTargetId] = bakeTarget;
	return bakeTargetId;
}

void sf::Renderer::DestroyBakeTarget(uint32_t bakeTargetId)
{
	std::unordered_map<uint32_t, BakeTarget>::iterator it = bakeTargets.find(bakeTargetId);
	assert(it != bakeTargets.end());
	if (boundFramebuffer == it->second.gl_framebuffer)
	{
		boundFramebuffer = 0;
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
	}
	glDeleteFramebuffers(1, &it->second.gl_framebuffer);
	glDeleteRenderbuffers(1, &it->second.gl_color);
	glDeleteRenderbuffers(1, &it->second.gl_depth);
	glDeleteFramebuffers(1, &it->second.gl_resolveFramebuffer);
	glDeleteRenderbuffers(1, &it->second.gl_resolveColor);
	bakeTargets.erase(it);
}

void sf::Renderer::ClearBakeTarget(uint32_t bakeTargetId, const glm::vec4& color, bool clearDepth)
{
	BindBakeTarget(bakeTargetId);
	glDisable(GL_SCISSOR_TEST);
	glClearColor(color.r, color.g, color.b, color.a);
	glDepthMask(GL_TRUE);
	glClear(GL_COLOR_BUFFER_BIT | (clearDepth ? GL_DEPTH_BUFFER_BIT : 0));
}

void sf::Renderer::DrawBakeMesh(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize,
	const Camera& camera, const Transform& cameraTransform, const Mesh& mesh, const Transform& meshTransform,
	const Material* materialOverride, bool matchDepth)
{
	const MeshData* meshData = mesh.GetSourceMeshData();
	assert(meshData != nullptr && meshData->vertexCountPerPrimitive == 3);
	BakeTarget& bakeTarget = BindBakeTarget(bakeTargetId);

	/* The frame's state is put back after */
	glm::uvec2 previousViewportSize = currentViewportSize;
	SharedGpuData previousSharedGpuData = sharedGpuData;
	glm::vec3 previousCameraRight = cameraRight, previousCameraUp = cameraUp, previousCameraForward = cameraForward;
	float previousCameraProjectionScaleY = cameraProjectionScaleY;
	bool previousCameraIsPerspective = cameraIsPerspective;

	/* glViewport measures y from the bottom */
	glViewport(viewportOffset.x, bakeTarget.size.y - viewportOffset.y - viewportSize.y, viewportSize.x, viewportSize.y);
	currentViewportSize = viewportSize;
	sharedGpuData.renderTargetSize = glm::vec2((float) viewportSize.x, (float) viewportSize.y);
	glm::mat4 cameraView, cameraProjection;
	SetCameraMatrices(camera, cameraTransform, cameraView, cameraProjection);
	sharedGpuData.modelMatrix = meshTransform.ComputeMatrix();
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);

	glEnable(GL_DEPTH_TEST);
	glDepthFunc(matchDepth ? GL_EQUAL : GL_LESS);
	glDepthMask(matchDepth ? GL_FALSE : GL_TRUE);

	if (meshGpuData.find(meshData) == meshGpuData.end()) // create mesh data if not there
		CreateMeshGpuData(meshData);
	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		const Material* material = materialOverride != nullptr ? materialOverride : mesh.materials[i];
		GlMaterial* materialToUse = GetOrCreateMaterial(material, meshData->vertexBufferLayout);
		materialToUse->Bind(rendererUniformVector, materialOverride != nullptr ? nullptr : &mesh.uniformOverrides[i]);

		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);
		glBindVertexArray(meshGpuData[meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glDrawElements(GL_TRIANGLES, drawEnd - drawStart, GL_UNSIGNED_INT, (void*)(drawStart * sizeof(uint32_t)));
	}

	glDepthFunc(GL_LESS);
	glDepthMask(GL_TRUE);
	currentViewportSize = previousViewportSize;
	sharedGpuData = previousSharedGpuData;
	cameraRight = previousCameraRight;
	cameraUp = previousCameraUp;
	cameraForward = previousCameraForward;
	cameraProjectionScaleY = previousCameraProjectionScaleY;
	cameraIsPerspective = previousCameraIsPerspective;
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);
}

void sf::Renderer::ReadBakeTarget(uint32_t bakeTargetId, Bitmap& outBitmap)
{
	std::unordered_map<uint32_t, BakeTarget>::iterator it = bakeTargets.find(bakeTargetId);
	assert(it != bakeTargets.end());
	outBitmap.Destroy();
	outBitmap.CreateSolid(DataType::u8, 4, it->second.size.x, it->second.size.y);
	glBlitNamedFramebuffer(it->second.gl_framebuffer, it->second.gl_resolveFramebuffer, 0, 0, it->second.size.x, it->second.size.y,
		0, 0, it->second.size.x, it->second.size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	/* glReadPixels returns the bottom row first, like bitmaps */
	glBindFramebuffer(GL_READ_FRAMEBUFFER, it->second.gl_resolveFramebuffer);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, it->second.size.x, it->second.size.y, GL_RGBA, GL_UNSIGNED_BYTE, outBitmap.buffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
}

void sf::Renderer::SetEnvironment(const std::string& hdrFilePath, DataType hdrDataType)
{
	std::cout << "[Renderer] Loading environment: " << hdrFilePath << std::endl;
	assert(hdrDataType == DataType::f16 || hdrDataType == DataType::f32);

	if (!environmentData.lookupTexture.isInitialized)
		GlIbl::GenerateLUT(environmentData.lookupTexture, hdrDataType);
	GlIbl::CubemapFromHdr(hdrFilePath, environmentData.envCubemap, hdrDataType);
	GlIbl::SpecularFromEnv(environmentData.envCubemap, environmentData.prefilterCubemap, hdrDataType);
	GlIbl::IrradianceFromEnv(environmentData.envCubemap, environmentData.irradianceCubemap, hdrDataType);

	GlSkybox::SetCubemap(&(environmentData.envCubemap));
}

void sf::Renderer::DrawMeshShading(const Mesh& mesh, const Transform& transform)
{
	assert(mesh.materials.size() == 1);
	assert(mesh.materials[0]->UsesMeshShader());

	sharedGpuData.modelMatrix = transform.ComputeMatrix();
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SharedGpuData, modelMatrix), sizeof(sharedGpuData.modelMatrix), &sharedGpuData.modelMatrix);

	GlMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[0], 0u);
	materialToUse->Bind(rendererUniformVector);
	glDrawMeshTasksNV(0, mesh.materials[0]->meshWorkGroupCount);
}

void sf::Renderer::DrawMesh(const Mesh& mesh, const Transform& transform)
{
	glEnable(GL_DEPTH_TEST);

	const MeshData* sourceMeshData = mesh.GetSourceMeshData();
	if (sourceMeshData == nullptr)
	{
		DrawMeshShading(mesh, transform);
		return;
	}

	const Sphere boundingSphere = mesh.GetBoundingSphere().ApplyTransform(transform);
	if (!FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition))
		return;
	bool withinDrawDistance = Debug::IsSphereCloserThan(boundingSphere, sharedGpuData.cameraPosition, debugConfig.drawDistance);
	if (debugConfig.meshBoundingSpheres && withinDrawDistance)
		Debug::AddMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData = mesh.GetMeshData(meshCamDis2);
	/* Impostor LODs have no mesh data */
	if (meshData == nullptr)
	{
		if (debugConfig.impostors && withinDrawDistance)
			Debug::AddImpostorQuad(boundingSphere, sharedGpuData.cameraPosition);
		DrawImpostor(mesh, transform);
		return;
	}
	if (meshData->vertexCount == 0)
		return;
	if (meshData->vertexCountPerPrimitive == 3)
		stats.meshTriangles += meshData->indexCount / 3;
	else
	{
		assert(meshData->vertexCountPerPrimitive == 4);
		stats.meshQuads += meshData->indexCount / 4;
	}
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) == nullptr);
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) == nullptr);

	if (meshGpuData.find(meshData) == meshGpuData.end()) // create mesh data if not there
		CreateMeshGpuData(meshData);

	sharedGpuData.modelMatrix = transform.ComputeMatrix();
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SharedGpuData, modelMatrix), sizeof(sharedGpuData.modelMatrix), &sharedGpuData.modelMatrix);

	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		GlMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[i], meshData->vertexBufferLayout);
		materialToUse->Bind(rendererUniformVector, &mesh.uniformOverrides[i]);

		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);

		glBindVertexArray(meshGpuData[meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		if (mesh.materials[i]->UsesTessellation())
		{
			assert(meshData->vertexCountPerPrimitive == mesh.materials[i]->tessPatchVertexCount);
			glPatchParameteri(GL_PATCH_VERTICES, mesh.materials[i]->tessPatchVertexCount);
			glDrawElements(GL_PATCHES, drawEnd - drawStart, GL_UNSIGNED_INT, (void*)(drawStart * sizeof(uint32_t)));
		}
		else
		{
			assert(meshData->vertexCountPerPrimitive == 3);
			glDrawElements(GL_TRIANGLES, drawEnd - drawStart, GL_UNSIGNED_INT, (void*)(drawStart * sizeof(uint32_t)));
		}
	}
}

void sf::Renderer::DrawSkinnedMesh(const SkinnedMesh& mesh, const Transform& transform)
{
	glEnable(GL_DEPTH_TEST);

	const MeshData* sourceMeshData = mesh.GetSourceMeshData();
	assert(sourceMeshData != nullptr && mesh.skeletonData != nullptr);

	const Sphere boundingSphere = mesh.GetBoundingSphere().ApplyTransform(transform);
	if (!FrustumCulling::IsSphereVisible(boundingSphere, sharedGpuData.cameraPosition))
		return;
	bool withinDrawDistance = Debug::IsSphereCloserThan(boundingSphere, sharedGpuData.cameraPosition, debugConfig.drawDistance);
	if (debugConfig.skinnedMeshBoundingSpheres && withinDrawDistance)
		Debug::AddSkinnedMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData  = mesh.GetMeshData(meshCamDis2);
	/* Impostor LODs have no mesh data, and impostors can't show the animation */
	if (meshData == nullptr || meshData->vertexCount == 0)
		return;
	assert(meshData->vertexCountPerPrimitive == 3);
	stats.skinnedMeshTriangles += meshData->indexCount / 3;
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);
	assert(meshData->vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr);

	if (meshGpuData.find(meshData) == meshGpuData.end()) // create mesh data if not there
		CreateMeshGpuData(meshData);

	assert(mesh.skeletonData != nullptr);
	if (skeletonSsbos.find(mesh.skeletonData) == skeletonSsbos.end()) // create skeleton ssbo if not there
	{
		uint32_t newSsbo;
		glGenBuffers(1, &newSsbo);
		skeletonSsbos[mesh.skeletonData] = newSsbo;
	}

	sharedGpuData.modelMatrix = transform.ComputeMatrix();
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SharedGpuData, modelMatrix), sizeof(sharedGpuData.modelMatrix), &sharedGpuData.modelMatrix);

	glBindBuffer(GL_SHADER_STORAGE_BUFFER, skeletonSsbos[mesh.skeletonData]);
	glBufferData(GL_SHADER_STORAGE_BUFFER, mesh.skeletonData->GetBoneCount() * sizeof(Transform), mesh.skeletonData->GetSkinningTransformBuffer(), GL_DYNAMIC_DRAW);

	for (uint32_t i = 0; i < meshData->pieceCount; i++)
	{
		GlMaterial* materialToUse = GetOrCreateMaterial(mesh.materials[i], meshData->vertexBufferLayout);
		materialToUse->Bind(rendererUniformVector, &mesh.uniformOverrides[i]);
		materialToUse->shader->SetUniform1i("animate", mesh.skeletonData->animate);

		uint32_t drawStart, drawEnd;
		meshData->GetPieceLimits(i, drawStart, drawEnd);

		glBindVertexArray(meshGpuData[meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, skeletonSsbos[mesh.skeletonData]);
		assert(meshData->vertexCountPerPrimitive == 3);
		glDrawElements(GL_TRIANGLES, drawEnd - drawStart, GL_UNSIGNED_INT, (void*)(drawStart * sizeof(uint32_t)));
	}

	if (debugConfig.skeletons && withinDrawDistance)
		Debug::AddSkeleton(mesh, transform);
	if (debugConfig.skeletonsModelSpace && withinDrawDistance)
		Debug::AddSkeletonModelSpace(mesh, transform);
}

void sf::Renderer::DrawParticleSystem(const ParticleSystem& particleSystem, const Transform& transform, float deltaTime)
{
	const Buffer::Layout& particleBufferLayout = particleSystem.particleBufferLayout;
	GlMaterial* materialToUse = GetOrCreateMaterial(particleSystem.material, particleSystem.meshData->vertexBufferLayout, particleBufferLayout);

	if (meshGpuData.find(particleSystem.meshData) == meshGpuData.end()) // create mesh data if not there
		CreateMeshGpuData(particleSystem.meshData);

	if (!particleSystem.IsDynamic())
	{
		materialToUse->Bind(rendererUniformVector);

		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
		glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SharedGpuData, modelMatrix), sizeof(sharedGpuData.modelMatrix), &sharedGpuData.modelMatrix);

		glBindVertexArray(meshGpuData[particleSystem.meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glDrawElementsInstanced(GL_TRIANGLES, particleSystem.meshData->indexCount, GL_UNSIGNED_INT, (void*)0, particleSystem.particleCount);
		return;
	}

	glDepthMask(GL_FALSE); // Do not write to depth buffer

	float cycleTotalTime = particleSystem.timeBetweenEmissions * (particleSystem.particleCount / particleSystem.particlesPerEmission);
	uint32_t particleSize = particleBufferLayout.GetSize();
	if (particleSystemData.find(particleSystem.id) == particleSystemData.end())
	{
		assert((particleSystem.particleCount % particleSystem.particlesPerEmission) == 0);
		ParticleSystemData newParticleData;
		newParticleData.particles.resize(particleSize * particleSystem.particleCount, 0);
		glGenBuffers(1, &newParticleData.gl_ssbo);
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, newParticleData.gl_ssbo);
		glBufferData(GL_SHADER_STORAGE_BUFFER, newParticleData.particles.size(), newParticleData.particles.data(), GL_DYNAMIC_DRAW);
		particleSystemData[particleSystem.id] = std::move(newParticleData);
	}
	ParticleSystemData& data = particleSystemData[particleSystem.id];
	data.material = particleSystem.material;
	data.meshData = particleSystem.meshData;
	assert(data.particles.size() == particleSize * particleSystem.particleCount);
	uint8_t* particles = data.particles.data();

	data.emitRequested |= particleSystem.emit;
	if (data.emissionTimer < 0.0f)
	{
		if (data.emitRequested)
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t emittingParticle = (data.currentParticle + i) % particleSystem.particleCount;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Position) != nullptr)
					*particleBufferLayout.Access<glm::vec3>(particles, Buffer::Component::Position, emittingParticle) = transform.position;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Rotation) != nullptr)
					*particleBufferLayout.Access<glm::quat>(particles, Buffer::Component::Rotation, emittingParticle) = transform.rotation;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Scale) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::Scale, emittingParticle) = transform.scale;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::SpawnTime) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::SpawnTime, emittingParticle) = data.cycleCurrentTime;

				if (particleSystem.onEmit != nullptr)
					particleSystem.onEmit(particleBufferLayout.Access(particles, emittingParticle));
			}
		}
		else
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t disablingParticle = (data.currentParticle + i) % particleSystem.particleCount;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::Scale) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::Scale, disablingParticle) = 0.0f;
				if (particleBufferLayout.GetComponentInfo(Buffer::Component::SpawnTime) != nullptr)
					*particleBufferLayout.Access<float>(particles, Buffer::Component::SpawnTime, disablingParticle) = -1.0f;
			}
		}

		/* particleCount is a multiple of particlesPerEmission, so an emission never wraps around the buffer */
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, data.gl_ssbo);
		glBufferSubData(GL_SHADER_STORAGE_BUFFER, particleSize * data.currentParticle, particleSize * particleSystem.particlesPerEmission,
			particleBufferLayout.Access(particles, data.currentParticle));

		data.emissionTimer += particleSystem.timeBetweenEmissions;
		if (data.emitRequested)
			data.particlesToWaitFor = particleSystem.particleCount;
		else if (data.particlesToWaitFor > 0u)
			data.particlesToWaitFor -= particleSystem.particlesPerEmission;
		data.currentParticle = (data.currentParticle + particleSystem.particlesPerEmission) % particleSystem.particleCount;
		data.emitRequested = false;
	}

	if (data.particlesToWaitFor != 0)
	{
		materialToUse->Bind(rendererUniformVector);
		/* The particle buffer goes after the material's buffers */
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (uint32_t) particleSystem.material->buffers.size(), data.gl_ssbo);

		materialToUse->shader->SetUniform1f("PARTICLE_CYCLE_TIME", data.cycleCurrentTime);
		materialToUse->shader->SetUniform1f("PARTICLE_LIFETIME", cycleTotalTime);

		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
		glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);

		glBindVertexArray(meshGpuData[particleSystem.meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glDrawElementsInstanced(GL_TRIANGLES, particleSystem.meshData->indexCount, GL_UNSIGNED_INT, (void*)0, particleSystem.particleCount);
	}

	data.emissionTimer -= deltaTime;
	data.cycleCurrentTime = glm::mod(data.cycleCurrentTime + deltaTime, cycleTotalTime);

	glDepthMask(GL_TRUE); // Restore depth mask
}

void sf::Renderer::DrawBitmapImage(const BitmapImage& bitmapImage, const ScreenCoordinates& screenCoordinates)
{
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);

	if (!spriteShader.Initialized())
		CreateSpriteGpuData();

	if (spriteTextures.find(bitmapImage.bitmap) == spriteTextures.end()) // create mesh data if not there
		spriteTextures[bitmapImage.bitmap].CreateFromBitmap(*bitmapImage.bitmap, GlTexture::ClampToEdge, false);

	glm::vec2 spriteTopLeft = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	if (bitmapImage.alignmentH != ALIGNMENT_LEFT) spriteTopLeft.x -= ((float)bitmapImage.bitmap->width) * (bitmapImage.alignmentH * 0.5f);
	if (bitmapImage.alignmentV != ALIGNMENT_LEFT) spriteTopLeft.y -= ((float)bitmapImage.bitmap->height) * (bitmapImage.alignmentV * 0.5f);
	spriteTopLeft = glm::vec2(glm::round(spriteTopLeft.x), glm::round(spriteTopLeft.y));
	spriteQuad.vertices[2] = spriteTopLeft;
	spriteQuad.vertices[0] = spriteTopLeft + glm::vec2(0.0f, (float)(bitmapImage.bitmap->height));
	spriteQuad.vertices[6] = spriteTopLeft + glm::vec2((float)(bitmapImage.bitmap->width), (float)(bitmapImage.bitmap->height));
	spriteQuad.vertices[4] = spriteTopLeft + glm::vec2((float)(bitmapImage.bitmap->width), 0.0f);

	spriteShader.Bind();
	spriteTextures[bitmapImage.bitmap].Bind(0);
	spriteShader.SetUniform1i("bitmap", 0);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

	glBindVertexArray(spriteQuad.gl_vao);
	glBindBuffer(GL_ARRAY_BUFFER, spriteQuad.gl_vertexBuffer);
	glBufferData(GL_ARRAY_BUFFER, sizeof(glm::vec2) * 2 * 4, spriteQuad.vertices, GL_DYNAMIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, spriteQuad.gl_indexBuffer);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint32_t) * 6, spriteQuad.indices, GL_DYNAMIC_DRAW);

	glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
}

void sf::Renderer::DrawBitmapBillboard(const BitmapBillboard& bitmapBillboard, const Transform& transform)
{
	if (bitmapBillboard.bitmap == nullptr || bitmapBillboard.bitmap->width == 0 || bitmapBillboard.bitmap->height == 0)
		return;
	if (!IsBillboardVisible(transform.position, bitmapBillboard.size))
		return;
	if (!billboardShader.Initialized())
		CreateBillboardGpuData();

	/* Mipmapped since billboards are usually seen smaller than the bitmap */
	if (billboardTextures.find(bitmapBillboard.bitmap) == billboardTextures.end())
		billboardTextures[bitmapBillboard.bitmap].CreateFromBitmap(*bitmapBillboard.bitmap, GlTexture::ClampToEdge, true);

	glm::vec2 bitmapSize((float) bitmapBillboard.bitmap->width, (float) bitmapBillboard.bitmap->height);
	/* Half of the quad's width and height so its 4 corners are at size from the center */
	glm::vec2 billboardHalfSize = bitmapSize * (bitmapBillboard.size / glm::length(bitmapSize));
	glm::vec3 right = cameraRight * billboardHalfSize.x;
	glm::vec3 up = cameraUp * billboardHalfSize.y;
	/* Bitmaps are stored bottom row first, so v goes up like the camera's up axis */
	const glm::vec2 corners[4] = { { -1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f } };
	uint32_t vertexSize = positionUvVertexLayout.GetSize();
	std::vector<uint8_t> vertices(4 * vertexSize);
	for (uint32_t i = 0; i < 4; i++)
	{
		*positionUvVertexLayout.Access<glm::vec3>(vertices.data(), Buffer::Component::Position, i) = transform.position + right * corners[i].x + up * corners[i].y;
		*positionUvVertexLayout.Access<glm::vec2>(vertices.data(), Buffer::Component::UV, i) = corners[i] * 0.5f + 0.5f;
	}

	billboardShader.Bind();
	billboardTextures[bitmapBillboard.bitmap].Bind(0);
	billboardShader.SetUniform1i("bitmap", 0);
	/* Transparent, hidden behind closer geometry without writing depth */
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

	glBindVertexArray(billboardQuad.gl_vao);
	glBindBuffer(GL_ARRAY_BUFFER, billboardQuad.gl_vertexBuffer);
	glBufferSubData(GL_ARRAY_BUFFER, 0, vertices.size(), vertices.data());
	glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glDepthFunc(GL_LESS);
	glDepthMask(GL_TRUE);
}

void sf::Renderer::DrawVectorBillboard(const VectorBillboard& vectorBillboard, const Transform& transform)
{
	if (vectorBillboard.vectorGraphic == nullptr)
		return;
	const glm::vec2& graphicSize = vectorBillboard.vectorGraphic->size;
	if (graphicSize.x <= 0.0f || graphicSize.y <= 0.0f)
		return;
	if (!IsBillboardVisible(transform.position, vectorBillboard.size))
		return;

	/* Half of the quad's width and height so its 4 corners are at size from the center */
	glm::vec2 billboardHalfSize = graphicSize * (vectorBillboard.size / glm::length(graphicSize));
	float worldUnitsPerGraphicUnit = billboardHalfSize.x * 2.0f / graphicSize.x;
	/* VectorGraphic coordinates start at the top left with y going down */
	glm::vec3 right = cameraRight * worldUnitsPerGraphicUnit;
	glm::vec3 down = -cameraUp * worldUnitsPerGraphicUnit;
	glm::vec3 topLeft = transform.position - cameraRight * billboardHalfSize.x + cameraUp * billboardHalfSize.y;
	float pixelsPerGraphicUnit = worldUnitsPerGraphicUnit * GetPixelsPerWorldUnit(transform.position);
	GlVector::DrawGraphicInWorld(*vectorBillboard.vectorGraphic, topLeft, right, down, pixelsPerGraphicUnit, sharedGpuData.cameraMatrix);
}

void sf::Renderer::DrawVectorImage(const VectorImage& vectorImage, const ScreenCoordinates& screenCoordinates)
{
	if (vectorImage.vectorGraphic == nullptr)
		return;
	glm::vec2 imageSize = vectorImage.vectorGraphic->size * vectorImage.scale;
	glm::vec2 imageTopLeft = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	if (vectorImage.alignmentH != ALIGNMENT_LEFT) imageTopLeft.x -= imageSize.x * (vectorImage.alignmentH * 0.5f);
	if (vectorImage.alignmentV != ALIGNMENT_LEFT) imageTopLeft.y -= imageSize.y * (vectorImage.alignmentV * 0.5f);
	imageTopLeft = glm::vec2(glm::round(imageTopLeft.x), glm::round(imageTopLeft.y));
	GlVector::DrawGraphic(*vectorImage.vectorGraphic, imageTopLeft, vectorImage.scale, glm::vec2(currentViewportSize.x, currentViewportSize.y));
}

void sf::Renderer::DrawText(const Text& text, const ScreenCoordinates& screenCoordinates)
{
	glm::vec2 anchor = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2) screenCoordinates.offset;
	GlVector::DrawText(text, anchor, glm::vec2(currentViewportSize.x, currentViewportSize.y));
}

sf::Renderer::Debug::Config& sf::Renderer::AccessDebugConfig()
{
	return debugConfig;
}

void sf::Renderer::DrawFramebuffer(const Framebuffer& framebuffer, float deltaTime)
{
	BindFramebufferForDraw(framebuffer);
	if (framebuffer.hasDepth)
		glEnable(GL_DEPTH_TEST);
	else
		glDisable(GL_DEPTH_TEST);

	/* Clear every render target using this framebuffer, bigger ones first so they do not clear the ones inside them */
	std::vector<uint32_t> clearOrder;
	for (uint32_t i = 0; i < renderTargets.size(); i++)
		if (renderTargets[i].framebuffer.id[0] == framebuffer.id[0])
			clearOrder.push_back(i);
	std::stable_sort(clearOrder.begin(), clearOrder.end(), [](uint32_t a, uint32_t b) {
		return GetRenderTargetArea(renderTargets[a]) > GetRenderTargetArea(renderTargets[b]); });
	for (uint32_t i : clearOrder)
	{
		BindRenderTarget(i);
		Clear(framebuffer.hasDepth);
	}

	/* For every scene, find the cameras and ui that render to targets using this framebuffer */
	for (sf::Scene* scene : sf::Scene::GetScenes())
	{
		auto cameraView = scene->GetRegistry().view<Base, Camera, Transform>();
		for (auto entity : cameraView)
		{
			auto [base_, camera_, transform_] = cameraView.get<Base, Camera, Transform>(entity);
			if (camera_.renderTargetId == ~0)
				continue;
			if (renderTargets[camera_.renderTargetId].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(camera_.renderTargetId);
			MaskContainedRenderTargets(camera_.renderTargetId);
			BindCamera(camera_, transform_);

			glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
			glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);

			auto meshRenderView = scene->GetRegistry().view<Base, Mesh, Transform>();
			for (auto entity : meshRenderView)
			{
				auto [base, mesh, transform] = meshRenderView.get<Base, Mesh, Transform>(entity);
				if (base.isEntityEnabled)
					DrawMesh(mesh, transform);
			}
			auto skinnedMeshRenderView = scene->GetRegistry().view<Base, SkinnedMesh, Transform>();
			for (auto entity : skinnedMeshRenderView)
			{
				auto [base, mesh, transform] = skinnedMeshRenderView.get<Base, SkinnedMesh, Transform>(entity);
				if (base.isEntityEnabled)
					DrawSkinnedMesh(mesh, transform);
			}
			auto particlesRenderView = scene->GetRegistry().view<Base, ParticleSystem, Transform>();
			for (auto entity : particlesRenderView)
			{
				auto [base, particleSystem, transform] = particlesRenderView.get<Base, ParticleSystem, Transform>(entity);
				if (base.isEntityEnabled)
					DrawParticleSystem(particleSystem, transform, deltaTime);
			}
			/* Billboards are transparent and do not write depth, so they go after everything else from back to front */
			struct BillboardDraw
			{
				float depth;
				const BitmapBillboard* bitmapBillboard;
				const VectorBillboard* vectorBillboard;
				const Transform* transform;
			};
			std::vector<BillboardDraw> billboardDraws;
			auto bitmapBillboardView = scene->GetRegistry().view<Base, BitmapBillboard, Transform>();
			for (auto entity : bitmapBillboardView)
			{
				auto [base, bitmapBillboard, transform] = bitmapBillboardView.get<Base, BitmapBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), &bitmapBillboard, nullptr, &transform });
			}
			auto vectorBillboardView = scene->GetRegistry().view<Base, VectorBillboard, Transform>();
			for (auto entity : vectorBillboardView)
			{
				auto [base, vectorBillboard, transform] = vectorBillboardView.get<Base, VectorBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					billboardDraws.push_back({ GetCameraDepth(transform.position), nullptr, &vectorBillboard, &transform });
			}
			std::sort(billboardDraws.begin(), billboardDraws.end(), [](const BillboardDraw& a, const BillboardDraw& b) { return a.depth > b.depth; });
			for (const BillboardDraw& billboardDraw : billboardDraws)
			{
				if (billboardDraw.bitmapBillboard != nullptr)
					DrawBitmapBillboard(*billboardDraw.bitmapBillboard, *billboardDraw.transform);
				else
					DrawVectorBillboard(*billboardDraw.vectorBillboard, *billboardDraw.transform);
			}
			if (debugConfig.colliders)
			{
				auto colliderView = scene->GetRegistry().view<Base, Collider, Transform>();
				for (auto entity : colliderView)
				{
					auto [base, collider, transform] = colliderView.get<Base, Collider, Transform>(entity);
					if (base.isEntityEnabled && Debug::IsColliderCloserThan(collider, transform, sharedGpuData.cameraPosition, debugConfig.drawDistance))
						Debug::AddCollider(collider, transform);
				}
			}

			DrawDebugLines();
		}

		glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
		glDisable(GL_STENCIL_TEST);

		for (uint32_t i = 0; i < renderTargets.size(); i++) // a bit brute force
		{
			if (renderTargets[i].framebuffer.id[0] != framebuffer.id[0])
				continue;

			BindRenderTarget(i);

			glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
			glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);

			auto bitmapImageRenderView = scene->GetRegistry().view<Base, BitmapImage, ScreenCoordinates>();
			for (auto entity : bitmapImageRenderView)
			{
				auto [base, bitmapImage, screenCooordinates] = bitmapImageRenderView.get<Base, BitmapImage, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && bitmapImage.renderTargetId == i)
					DrawBitmapImage(bitmapImage, screenCooordinates);
			}
			auto vectorImageRenderView = scene->GetRegistry().view<Base, VectorImage, ScreenCoordinates>();
			for (auto entity : vectorImageRenderView)
			{
				auto [base, vectorImage, screenCooordinates] = vectorImageRenderView.get<Base, VectorImage, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && vectorImage.renderTargetId == i)
					DrawVectorImage(vectorImage, screenCooordinates);
			}
			auto textRenderView = scene->GetRegistry().view<Base, Text, ScreenCoordinates>();
			for (auto entity : textRenderView)
			{
				auto [base, text, screenCooordinates] = textRenderView.get<Base, Text, ScreenCoordinates>(entity);
				if (base.isEntityEnabled && text.renderTargetId == i)
					DrawText(text, screenCooordinates);
			}
		}
	}
}

void sf::Renderer::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	GlVector::InvalidateGraphic(vectorGraphic);
}

void sf::Renderer::InvalidateMeshData(const MeshData& meshData)
{
	EraseParticleSystems(nullptr, &meshData);
	if (meshGpuData.find(&meshData) == meshGpuData.end())
		return;
	MeshGpuData& mgd = meshGpuData[&meshData];
	glDeleteBuffers(1, &mgd.gl_vertexBuffer);
	glDeleteBuffers(1, &mgd.gl_indexBuffer);
	glDeleteVertexArrays(1, &mgd.gl_vao);
	meshGpuData.erase(&meshData);
	printf("[Renderer] Invalidated GPU mesh for %p\n", &meshData);
}

void sf::Renderer::InvalidateSkeletonData(const SkeletonData& skeletonData)
{
	if (skeletonSsbos.find(&skeletonData) == skeletonSsbos.end())
		return;
	glDeleteBuffers(1, &skeletonSsbos[&skeletonData]);
	skeletonSsbos.erase(&skeletonData);
	printf("[Renderer] Invalidated GPU skeleton for %p\n", &skeletonData);
}

void sf::Renderer::InvalidateLODGroup(const LODGroup& lodGroup)
{
	std::unordered_map<const LODGroup*, ImpostorDrawData>::iterator impostorIt = impostorDrawData.find(&lodGroup);
	if (impostorIt != impostorDrawData.end())
	{
		InvalidateMaterial(impostorIt->second.material);
		impostorIt->second.impostor.Destroy();
		impostorDrawData.erase(impostorIt);
		printf("[Renderer] Invalidated impostor for LOD group %p\n", &lodGroup);
	}
	uint32_t count = 0;
	for (const LOD& lod : lodGroup.lods)
	{
		/* Only custom meshes belong to the group */
		if (lod.type != LODType::CustomMesh)
			continue;
		EraseParticleSystems(nullptr, lod.customMesh);
		if (meshGpuData.find(lod.customMesh) == meshGpuData.end())
			continue;
		MeshGpuData& mgd = meshGpuData[lod.customMesh];
		glDeleteBuffers(1, &mgd.gl_vertexBuffer);
		glDeleteBuffers(1, &mgd.gl_indexBuffer);
		glDeleteVertexArrays(1, &mgd.gl_vao);
		meshGpuData.erase(lod.customMesh);
		printf("[Renderer] Invalidated GPU mesh for %p\n", lod.customMesh);
		count++;
	}
	printf("[Renderer] Invalidated %u GPU meshes for LOD group %p\n", count, &lodGroup);
}

void sf::Renderer::InvalidateMaterial(const Material& material)
{
	EraseParticleSystems(&material, nullptr);
	if (materials.find(&material) == materials.end())
		return;
	for (auto& p : materials[&material])
	{
		p.second->Delete();
		delete p.second;
	}
	materials.erase(&material);
	printf("[Renderer] Invalidated GPU material for %p\n", &material);
}

void sf::Renderer::Terminate()
{
	for (auto& pair : meshGpuData)
	{
		glDeleteVertexArrays(1, &(pair.second.gl_vao));
		glDeleteBuffers(1, &(pair.second.gl_indexBuffer));
		glDeleteBuffers(1, &(pair.second.gl_vertexBuffer));
	}
	meshGpuData.clear();

	for (auto& pair : skeletonSsbos)
		glDeleteBuffers(1, &pair.second);
	skeletonSsbos.clear();

	for (auto& pair : particleSystemData)
		glDeleteBuffers(1, &pair.second.gl_ssbo);
	particleSystemData.clear();

	for (auto& pair : materials)
	{
		for (auto& p : pair.second)
		{
			p.second->Delete();
			delete p.second;
		}
	}
	materials.clear();
	for (std::pair<const LODGroup* const, ImpostorDrawData>& pair : impostorDrawData)
		pair.second.impostor.Destroy();
	impostorDrawData.clear();

	if (debugLines_gl_vao != ~0U)
	{
		glDeleteBuffers(1, &debugLines_gl_vbo);
		glDeleteVertexArrays(1, &debugLines_gl_vao);
		debugLines_gl_vao = debugLines_gl_vbo = ~0U;
	}

	if (billboardShader.Initialized())
	{
		glDeleteBuffers(1, &billboardQuad.gl_vertexBuffer);
		glDeleteBuffers(1, &billboardQuad.gl_indexBuffer);
		glDeleteVertexArrays(1, &billboardQuad.gl_vao);
	}
	for (auto& pair : billboardTextures)
		pair.second.Delete();
	billboardTextures.clear();

	GlVector::Terminate();

	environmentData.envTexture.Delete();
	environmentData.envCubemap.Delete();
	environmentData.irradianceCubemap.Delete();
	environmentData.prefilterCubemap.Delete();
	environmentData.lookupTexture.Delete();
}
