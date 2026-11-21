#include <Renderer/Renderer.h>
#include <Renderer/FrustumCulling.h>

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
#include <Bitmap.h>
#include <Hash.h>

#include <Renderer/Gl/GlSkybox.h>
#include <Renderer/Gl/GlIbl.h>
#include <Renderer/Gl/GlMaterial.h>

#include <SebTextFontData.h>
#include <SebTextTextData.h>
#include <SebTextRenderData.h>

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

	struct TextGpuData
	{
		SebText::TextData textData;
		uint32_t gl_ssbo_perInstanceData;
		uint32_t gl_ssbo_bezierData;
		uint32_t gl_ssbo_glyphMetaData;
		uint32_t gl_ssbo_lastCharPerLine;
		uint32_t gl_ubo_layoutData;
		TextGpuData(const std::string& text, const SebText::FontData& fontData) : textData(text, fontData) {}
	};
	MeshGpuData textMeshGpuData = { ~0U, ~0U, ~0U };
	std::unordered_map<unsigned, SebText::FontData> fontPathToFontData;
	std::unordered_map<unsigned, std::unordered_map<unsigned, TextGpuData>> fontPathAndStringToTextData;
	std::vector<SebText::GlyphRenderData> prevGlyphRenderData;
	SebText::LayoutSettings textLayoutSettings;
	GlShader textShader;

	struct SharedGpuData
	{
		glm::mat4 modelMatrix;
		glm::mat4 cameraMatrix;
		glm::vec3 cameraPosition;
		glm::vec2 renderTargetSize;
	};
	uint32_t sharedGpuData_gl_ubo;
	SharedGpuData sharedGpuData;

	std::unordered_map<const SkeletonData*, uint32_t> skeletonSsbos;
	std::unordered_map<const MeshData*, MeshGpuData> meshGpuData;
	std::unordered_map<const ParticleSystem*, ParticleSystemData> particleSystemData;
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

	void CreateTextGpuData(const char* fontPath, const char* string, const SebText::TextRenderData& trd, const SebText::TextData& td)
	{
		unsigned fontPathHash = Hash::SimpleStringHash(fontPath);
		unsigned stringHash = Hash::SimpleStringHash(string);

		std::vector<SebText::InstanceData> instanceData;
		SebText::CreateInstanceData(instanceData, fontPathAndStringToTextData[fontPathHash].at(stringHash).textData, prevGlyphRenderData, textLayoutSettings);

		glGenBuffers(1, &(fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_perInstanceData));
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_perInstanceData);
		glBufferData(GL_SHADER_STORAGE_BUFFER, instanceData.size() * sizeof(SebText::InstanceData), instanceData.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &(fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_bezierData));
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_bezierData);
		glBufferData(GL_SHADER_STORAGE_BUFFER, trd.BezierPoints.size() * sizeof(glm::vec2), trd.BezierPoints.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &(fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_glyphMetaData));
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_glyphMetaData);
		glBufferData(GL_SHADER_STORAGE_BUFFER, trd.GlyphMetaData.size() * sizeof(int), trd.GlyphMetaData.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &(fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_lastCharPerLine));
		glBindBuffer(GL_SHADER_STORAGE_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_lastCharPerLine);
		glBufferData(GL_SHADER_STORAGE_BUFFER, td.LastCharacterPerLine.size() * sizeof(int), td.LastCharacterPerLine.data(), GL_STATIC_DRAW);

		glGenBuffers(1, &(fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ubo_layoutData));
		glBindBuffer(GL_UNIFORM_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ubo_layoutData);
		glBufferData(GL_UNIFORM_BUFFER, sizeof(SebText::LayoutSettings), &textLayoutSettings, GL_DYNAMIC_DRAW);
	}

	GlMaterial* GetOrCreateMaterial(const Material* material, Buffer::Layout vertexBufferLayout)
	{
		assert(material != nullptr);

		/* vertexBufferLayout can be null if using mesh shading */
		uint32_t secondKey = vertexBufferLayout.GetBitmask();

		if (materials.find(material) != materials.end() && materials[material].find(secondKey) != materials[material].end())
			return materials[material][secondKey];

		GlMaterial* newMaterial = new GlMaterial();
		newMaterial->Create(material, vertexBufferLayout);
		materials[material][secondKey] = newMaterial;
		return newMaterial;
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
	glm::uvec2 viewportTopLeft = glm::uvec2(
		renderTarget.framebuffer.size->x * renderTarget.topLeftOrigin.x + renderTarget.topLeftOffset.x,
		renderTarget.framebuffer.size->y * renderTarget.topLeftOrigin.y + renderTarget.topLeftOffset.y);
	glm::uvec2 viewportBottomRight = glm::uvec2(
		renderTarget.framebuffer.size->x * renderTarget.bottomRightOrigin.x + renderTarget.bottomRightOffset.x,
		renderTarget.framebuffer.size->y * renderTarget.bottomRightOrigin.y + renderTarget.bottomRightOffset.y);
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

	glm::mat4 cameraProjection, cameraView;
	if (camera.perspective)
	{
		if (aspectRatio == aspectRatio) // only if aspectRatio is not nan, it is nan when fullscreen and not visible
			cameraProjection = glm::perspective(
				camera.fieldOfView,
				aspectRatio,
				camera.nearClippingPlane,
				camera.farClippingPlane);
	}
	else
	{
		if (aspectRatio >= 1.0)
			cameraProjection = glm::ortho(
				-aspectRatio / 2.0f * camera.orthographicScale,
				aspectRatio / 2.0f * camera.orthographicScale,
				-0.5f * camera.orthographicScale,
				0.5f * camera.orthographicScale,
				camera.nearClippingPlane,
				camera.farClippingPlane);
		else
			cameraProjection = glm::ortho(
				-0.5f * camera.orthographicScale,
				0.5f * camera.orthographicScale,
				-1.0f / aspectRatio / 2.0f * camera.orthographicScale,
				1.0f / aspectRatio / 2.0f * camera.orthographicScale,
				camera.nearClippingPlane,
				camera.farClippingPlane);
	}

	cameraView = (glm::mat4)glm::conjugate(cameraTransform.rotation);
	cameraView = glm::translate(cameraView, -cameraTransform.position);

	sharedGpuData.cameraMatrix = cameraProjection * cameraView;
	sharedGpuData.cameraPosition = cameraTransform.position;

	GlSkybox::Draw(cameraView, cameraProjection);
}

sf::Renderer::Stats sf::Renderer::FrameEnd()
{
	Debug::FrameEnd();
	Stats toReturn = stats;
	stats = Stats();
	return toReturn;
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
	if (debugConfig.meshBoundingSpheres)
		Debug::AddMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData = mesh.GetMeshData(meshCamDis2);
	assert(meshData != nullptr);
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
	if (debugConfig.skinnedMeshBoundingSpheres)
		Debug::AddSkinnedMeshBoundingSphere(boundingSphere);
	float meshCamDis2 = glm::distance2(boundingSphere.center, sharedGpuData.cameraPosition);
	const MeshData* meshData  = mesh.GetMeshData(meshCamDis2);
	assert(meshData != nullptr);
	if (meshData->vertexCount == 0)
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

	if (debugConfig.skeletons)
		Debug::AddSkeleton(mesh, transform);
	if (debugConfig.skeletonsModelSpace)
		Debug::AddSkeletonModelSpace(mesh, transform);
}

void sf::Renderer::DrawParticleSystem(const ParticleSystem& particleSystem, const Transform& transform, float deltaTime)
{
	GlMaterial* materialToUse = GetOrCreateMaterial(particleSystem.material, particleSystem.meshData->vertexBufferLayout);
	assert(!particleSystem.dynamic || particleSystem.material->buffers.size() == 1);
	Buffer::Layout particleBufferLayout = particleSystem.material->buffers[0].layout;
	uint8_t* perParticleBuffer = particleSystem.material->buffers[0].pointer;
	uint32_t particleBufferSize = particleSystem.material->buffers[0].size;

	if (meshGpuData.find(particleSystem.meshData) == meshGpuData.end()) // create mesh data if not there
		CreateMeshGpuData(particleSystem.meshData);

	if (!particleSystem.dynamic)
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
	if (particleSystemData.find(&particleSystem) == particleSystemData.end())
	{
		assert((particleSystem.particleCount % particleSystem.particlesPerEmission) == 0);
		ParticleSystemData newParticleData;
		memset(perParticleBuffer, 0, particleBufferSize);
		materialToUse->UpdateBufferData(0);
		particleSystemData[&particleSystem] = newParticleData;
	}

	particleSystemData[&particleSystem].emitRequested |= particleSystem.emit;
	if (particleSystemData[&particleSystem].emissionTimer < 0.0f)
	{
		if (particleSystemData[&particleSystem].emitRequested)
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t emittingParticle = (particleSystemData[&particleSystem].currentParticle + i) % particleSystem.particleCount;
				glm::vec3* emittingParticlePosition = particleBufferLayout.Access<glm::vec3>(perParticleBuffer, Buffer::Component::Position, emittingParticle);
				glm::quat* emittingParticleRotation = particleBufferLayout.Access<glm::quat>(perParticleBuffer, Buffer::Component::Rotation, emittingParticle);
				float* emittingParticleScale = particleBufferLayout.Access<float>(perParticleBuffer, Buffer::Component::Scale, emittingParticle);
				float* emittingParticleSpawnTime = particleBufferLayout.Access<float>(perParticleBuffer, Buffer::Component::SpawnTime, emittingParticle);

				*emittingParticlePosition = transform.position;
				*emittingParticleRotation = transform.rotation;
				*emittingParticleScale = transform.scale;
				*emittingParticleSpawnTime = particleSystemData[&particleSystem].cycleCurrentTime;

				if (particleSystem.initialTransform != nullptr)
				{
					Transform initial = particleSystem.initialTransform();
					*emittingParticlePosition += transform.rotation * initial.position;
					*emittingParticleRotation *= initial.rotation;
					*emittingParticleScale *= initial.scale;
				}
			}
		}
		else
		{
			for (uint32_t i = 0; i < particleSystem.particlesPerEmission; i++)
			{
				uint32_t disablingParticle = (particleSystemData[&particleSystem].currentParticle + i) % particleSystem.particleCount;
				float* disablingParticleScale = particleBufferLayout.Access<float>(perParticleBuffer, Buffer::Component::Scale, disablingParticle);
				float* disablingParticleSpawnTime = particleBufferLayout.Access<float>(perParticleBuffer, Buffer::Component::SpawnTime, disablingParticle);

				*disablingParticleScale = 0.0f;
				*disablingParticleSpawnTime = -1.0f;
			}
		}

		materialToUse->UpdateBufferData(0,
			particleBufferLayout.GetSize() * particleSystemData[&particleSystem].currentParticle,
			particleBufferLayout.GetSize() * particleSystem.particlesPerEmission);

		particleSystemData[&particleSystem].emissionTimer += particleSystem.timeBetweenEmissions;
		if (particleSystemData[&particleSystem].emitRequested)
			particleSystemData[&particleSystem].particlesToWaitFor = particleSystem.particleCount;
		else if (particleSystemData[&particleSystem].particlesToWaitFor > 0u)
			particleSystemData[&particleSystem].particlesToWaitFor -=  particleSystem.particlesPerEmission;
		particleSystemData[&particleSystem].currentParticle = (particleSystemData[&particleSystem].currentParticle + particleSystem.particlesPerEmission) % particleSystem.particleCount;
		particleSystemData[&particleSystem].emitRequested = false;
	}

	if (particleSystemData[&particleSystem].particlesToWaitFor != 0)
	{
		materialToUse->Bind(rendererUniformVector);

		materialToUse->shader->SetUniform1f("PARTICLE_CYCLE_TIME", particleSystemData[&particleSystem].cycleCurrentTime);
		materialToUse->shader->SetUniform1f("PARTICLE_LIFETIME", cycleTotalTime);

		sharedGpuData.modelMatrix = transform.ComputeMatrix();
		glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
		glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), &sharedGpuData, GL_DYNAMIC_DRAW);

		glBindVertexArray(meshGpuData[particleSystem.meshData].gl_vao);
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
		glDrawElementsInstanced(GL_TRIANGLES, particleSystem.meshData->indexCount, GL_UNSIGNED_INT, (void*)0, particleSystem.particleCount);
	}

	particleSystemData[&particleSystem].emissionTimer -= deltaTime;
	particleSystemData[&particleSystem].cycleCurrentTime = glm::mod(particleSystemData[&particleSystem].cycleCurrentTime + deltaTime, cycleTotalTime);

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
	static bool reported = false;
	if (!reported)
		printf("[Renderer] BitmapBillboard is only supported by the NVRHI renderer\n");
	reported = true;
}

void sf::Renderer::DrawVectorBillboard(const VectorBillboard& vectorBillboard, const Transform& transform)
{
	static bool reported = false;
	if (!reported)
		printf("[Renderer] VectorBillboard is only supported by the NVRHI renderer\n");
	reported = true;
}

void sf::Renderer::DrawVectorImage(const VectorImage& vectorImage, const ScreenCoordinates& screenCoordinates)
{
	static bool reported = false;
	if (!reported)
		printf("[Renderer] VectorImage is only supported by the NVRHI renderer\n");
	reported = true;
}

void sf::Renderer::DrawText(const Text& text, const ScreenCoordinates& screenCoordinates)
{
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);

	unsigned fontPathHash = Hash::SimpleStringHash(text.fontPath);
	unsigned stringHash = Hash::SimpleStringHash(text.string);
	if (fontPathToFontData.find(fontPathHash) == fontPathToFontData.end())
		fontPathToFontData.insert({ fontPathHash, SebText::FontData(text.fontPath) });
	if (fontPathAndStringToTextData.find(fontPathHash) == fontPathAndStringToTextData.end() || fontPathAndStringToTextData[fontPathHash].find(stringHash) == fontPathAndStringToTextData[fontPathHash].end())
	{
		fontPathAndStringToTextData.insert({ fontPathHash, std::unordered_map<unsigned, TextGpuData>() });
		fontPathAndStringToTextData[fontPathHash].insert({ stringHash, TextGpuData(text.string, fontPathToFontData.at(fontPathHash)) });
		SebText::TextData& td = fontPathAndStringToTextData[fontPathHash].at(stringHash).textData;
		if (td.PrintableCharacters.size() > 0)
		{
			SebText::TextRenderData trd = SebText::CreateRenderData(td.UniquePrintableCharacters, fontPathToFontData.at(fontPathHash));
			prevGlyphRenderData = trd.AllGlyphData;
			CreateTextGpuData(text.fontPath, text.string, trd, td);
		}
	}
	if (textMeshGpuData.gl_indexBuffer == ~0U)
	{
		glGenVertexArrays(1, &textMeshGpuData.gl_vao);
		glGenBuffers(1, &textMeshGpuData.gl_vertexBuffer);
		glGenBuffers(1, &textMeshGpuData.gl_indexBuffer);

		glBindVertexArray(textMeshGpuData.gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, textMeshGpuData.gl_vertexBuffer);

		// update vertices
		glBufferData(GL_ARRAY_BUFFER, 4 * sizeof(SebText::Vertex), SebText::MeshVertices, GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, textMeshGpuData.gl_indexBuffer);
		// update indices to draw
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(unsigned int), SebText::MeshIndices, GL_STATIC_DRAW);

		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SebText::Vertex), (void*)0);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SebText::Vertex), (void*)(sizeof(glm::vec3)));

		glBindBuffer(GL_ARRAY_BUFFER, textMeshGpuData.gl_vertexBuffer);
		glBufferData(GL_ARRAY_BUFFER, 4 * sizeof(SebText::Vertex), SebText::MeshVertices, GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, textMeshGpuData.gl_indexBuffer);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, 6 * sizeof(unsigned int), SebText::MeshIndices, GL_STATIC_DRAW);

		glBindVertexArray(0);
	}

	textLayoutSettings.FontSize = text.size;
	textLayoutSettings.AlignmentH = text.alignmentH;
	textLayoutSettings.AlignmentV = text.alignmentV;
	glBindBuffer(GL_UNIFORM_BUFFER, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ubo_layoutData);
	glBufferData(GL_UNIFORM_BUFFER, sizeof(SebText::LayoutSettings), &textLayoutSettings, GL_DYNAMIC_DRAW);

	if (!textShader.Initialized())
	{
		Material textMat;
		textMat.vertShaderFilePath = "vendor/sebtext/shader.vert";
		textMat.fragShaderFilePath = "vendor/sebtext/shader.frag";
		textShader.Create(textMat, positionUvVertexLayout);
	}

	textShader.Bind();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
	textShader.SetUniform4fv("textCol", &text.color.r);
	glm::vec2 targetOffset = screenCoordinates.origin * glm::vec2(currentViewportSize.x, currentViewportSize.y) + (glm::vec2)screenCoordinates.offset;
	textShader.SetUniform2fv("globalOffset", &targetOffset.x);
	textShader.SetUniform1i("lineCount", fontPathAndStringToTextData[fontPathHash].at(stringHash).textData.LineCount);

	glBindVertexArray(textMeshGpuData.gl_vao);
	glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_perInstanceData);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_bezierData);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_glyphMetaData);
	glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ssbo_lastCharPerLine);
	glBindBufferBase(GL_UNIFORM_BUFFER, 5, fontPathAndStringToTextData[fontPathHash].at(stringHash).gl_ubo_layoutData);

	glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, (void*)0, fontPathAndStringToTextData[fontPathHash].at(stringHash).textData.PrintableCharacters.size());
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

	/* Clear very render target using this framebuffer */
	for (uint32_t i = 0; i < renderTargets.size(); i++)
	{
		if (renderTargets[i].framebuffer.id[0] != framebuffer.id[0])
			continue;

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
			auto bitmapBillboardView = scene->GetRegistry().view<Base, BitmapBillboard, Transform>();
			for (auto entity : bitmapBillboardView)
			{
				auto [base, bitmapBillboard, transform] = bitmapBillboardView.get<Base, BitmapBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					DrawBitmapBillboard(bitmapBillboard, transform);
			}
			auto vectorBillboardView = scene->GetRegistry().view<Base, VectorBillboard, Transform>();
			for (auto entity : vectorBillboardView)
			{
				auto [base, vectorBillboard, transform] = vectorBillboardView.get<Base, VectorBillboard, Transform>(entity);
				if (base.isEntityEnabled)
					DrawVectorBillboard(vectorBillboard, transform);
			}
			if (debugConfig.colliders)
			{
				auto colliderView = scene->GetRegistry().view<Base, Collider, Transform>();
				for (auto entity : colliderView)
				{
					auto [base, collider, transform] = colliderView.get<Base, Collider, Transform>(entity);
					if (base.isEntityEnabled)
						Debug::AddCollider(collider, transform);
				}
			}

			DrawDebugLines();
		}

		glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);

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
}

void sf::Renderer::InvalidateMeshData(const MeshData& meshData)
{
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
	uint32_t count = 0;
	for (const LOD& lod : lodGroup.lods)
	{
		if (meshGpuData.find(lod.meshData) == meshGpuData.end())
			continue;
		MeshGpuData& mgd = meshGpuData[lod.meshData];
		glDeleteBuffers(1, &mgd.gl_vertexBuffer);
		glDeleteBuffers(1, &mgd.gl_indexBuffer);
		glDeleteVertexArrays(1, &mgd.gl_vao);
		meshGpuData.erase(lod.meshData);
		printf("[Renderer] Invalidated GPU mesh for %p\n", lod.meshData);
		count++;
	}
	printf("[Renderer] Invalidated %u GPU meshes for LOD group %p\n", count, &lodGroup);
}

void sf::Renderer::InvalidateParticleSystem(const ParticleSystem& particleSystem)
{
	if (particleSystemData.find(&particleSystem) == particleSystemData.end())
		return;
	glDeleteBuffers(1, &particleSystemData[&particleSystem].gl_ssbo);
	particleSystemData.erase(&particleSystem);
	printf("[Renderer] Invalidated GPU particle system for %p\n", &particleSystem);
}

void sf::Renderer::InvalidateMaterial(const Material& material)
{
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

	if (debugLines_gl_vao != ~0U)
	{
		glDeleteBuffers(1, &debugLines_gl_vbo);
		glDeleteVertexArrays(1, &debugLines_gl_vao);
		debugLines_gl_vao = debugLines_gl_vbo = ~0U;
	}

	environmentData.envTexture.Delete();
	environmentData.envCubemap.Delete();
	environmentData.irradianceCubemap.Delete();
	environmentData.prefilterCubemap.Delete();
	environmentData.lookupTexture.Delete();
}
