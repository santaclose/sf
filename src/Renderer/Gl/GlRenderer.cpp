#include <Renderer/Renderer.h>
#include <Renderer/Backend.h>

#include <assert.h>
#include <cstring>
#include <iostream>
#include <unordered_map>

#include <glad/glad.h>

#include <Material.h>
#include <Bitmap.h>

#include <Renderer/Gl/GlSkybox.h>
#include <Renderer/Gl/GlIbl.h>
#include <Renderer/Gl/GlMaterial.h>
#include <Renderer/Gl/GlVector.h>

namespace sf::Renderer
{
	struct MeshGpuData
	{
		uint32_t gl_vertexBuffer;
		uint32_t gl_indexBuffer;
		uint32_t gl_vao;
	};

	/* One quad rewritten for every sprite and bitmap billboard */
	struct BitmapQuad
	{
		uint32_t gl_vertexBuffer;
		uint32_t gl_indexBuffer;
		uint32_t gl_vao;
	};
	BitmapQuad bitmapQuad;
	GlShader spriteShader;
	GlShader billboardShader;
	/* A bitmap has one texture for all the materials using it. Sprites and billboards have their own
	since OpenGL textures store how they are sampled, and those clamp to the edge */
	std::unordered_map<const sf::Bitmap*, GlTexture> materialTextures;
	std::unordered_map<const sf::Bitmap*, GlTexture> spriteTextures;
	std::unordered_map<const sf::Bitmap*, GlTexture> billboardTextures; // with mipmaps, unlike spriteTextures

	uint32_t sharedGpuData_gl_ubo;
	SharedGpuData uploadedSharedGpuData;
	bool sharedGpuDataUploaded = false;

	std::unordered_map<const SkeletonData*, uint32_t> skeletonSsbos;
	std::unordered_map<const MeshData*, MeshGpuData> meshGpuData;
	std::unordered_map<uint32_t, uint32_t> particleSsbos; // by ParticleSystem::id
	std::unordered_map<const Material*, std::unordered_map<uint64_t, GlMaterial*>> materials;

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

	Material lineMaterial;
	uint32_t debugLines_gl_vao = ~0U;
	uint32_t debugLines_gl_vbo = ~0U;

	/* Uploads SharedGpuData if it changed since the last draw and binds it */
	void BindSharedGpuData()
	{
		const SharedGpuData& sharedGpuData = GetSharedGpuData();
		if (!sharedGpuDataUploaded || memcmp(&uploadedSharedGpuData, &sharedGpuData, sizeof(SharedGpuData)) != 0)
		{
			glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
			glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SharedGpuData), &sharedGpuData);
			uploadedSharedGpuData = sharedGpuData;
			sharedGpuDataUploaded = true;
		}
		glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuData_gl_ubo);
	}

	/* The depth state everything goes back to is Write */
	void SetDepthMode(DepthMode depthMode)
	{
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(depthMode == DepthMode::MatchExisting ? GL_EQUAL : GL_LESS);
		glDepthMask(depthMode == DepthMode::Write ? GL_TRUE : GL_FALSE);
	}

	uint32_t boundFramebuffer = 0;
	void BindFramebufferForDraw(const Framebuffer& framebuffer)
	{
		if (*framebuffer.id == boundFramebuffer)
			return;
		boundFramebuffer = *framebuffer.id;
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, boundFramebuffer);
	}

	const MeshGpuData& GetOrCreateMeshGpuData(const sf::MeshData* mesh)
	{
		std::unordered_map<const MeshData*, MeshGpuData>::iterator it = meshGpuData.find(mesh);
		if (it != meshGpuData.end())
			return it->second;

		MeshGpuData& gpuData = meshGpuData[mesh];
		glGenVertexArrays(1, &gpuData.gl_vao);
		glGenBuffers(1, &gpuData.gl_vertexBuffer);
		glGenBuffers(1, &gpuData.gl_indexBuffer);

		glBindVertexArray(gpuData.gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, gpuData.gl_vertexBuffer);
		glBufferData(GL_ARRAY_BUFFER, mesh->vertexCount * mesh->vertexBufferLayout.GetSize(), mesh->vertexBuffer, GL_STATIC_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpuData.gl_indexBuffer);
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

		glBindVertexArray(0);
		return gpuData;
	}

	void CreateBitmapQuadGpuData()
	{
		const Buffer::Layout& layout = GetQuadVertexLayout();
		Material spriteMat;
		spriteMat.vertShaderFilePath = "assets/shaders/sprite.vert";
		spriteMat.fragShaderFilePath = "assets/shaders/sprite.frag";
		spriteShader.Create(spriteMat, { layout });
		Material billboardMat;
		billboardMat.vertShaderFilePath = "assets/shaders/billboard.vert";
		billboardMat.fragShaderFilePath = "assets/shaders/sprite.frag";
		billboardShader.Create(billboardMat, { layout });

		const uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };
		glGenVertexArrays(1, &bitmapQuad.gl_vao);
		glGenBuffers(1, &bitmapQuad.gl_vertexBuffer);
		glGenBuffers(1, &bitmapQuad.gl_indexBuffer);

		glBindVertexArray(bitmapQuad.gl_vao);
		glBindBuffer(GL_ARRAY_BUFFER, bitmapQuad.gl_vertexBuffer);
		glBufferData(GL_ARRAY_BUFFER, 4 * layout.GetSize(), nullptr, GL_DYNAMIC_DRAW);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bitmapQuad.gl_indexBuffer);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, layout.GetSize(),
			(void*)(uint64_t) layout.GetComponentInfo(Buffer::Component::Position)->byteOffset);
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, layout.GetSize(),
			(void*)(uint64_t) layout.GetComponentInfo(Buffer::Component::UV)->byteOffset);

		glBindVertexArray(0);
	}

	GlMaterial* GetOrCreateMaterial(const Material* material, const ShaderVariant& variant)
	{
		assert(material != nullptr);

		uint64_t secondKey = variant.GetKey();

		if (materials.find(material) != materials.end() && materials[material].find(secondKey) != materials[material].end())
			return materials[material][secondKey];

		GlMaterial* newMaterial = new GlMaterial();
		newMaterial->Create(material, variant);
		materials[material][secondKey] = newMaterial;
		return newMaterial;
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
	/* A bake during a frame, like an impostor's, binds its own framebuffer and viewport, EndBake puts back the frame's */
	uint32_t frameFramebuffer = 0;
	GLint frameViewport[4];

	BakeTarget& BindBakeTarget(uint32_t bakeTargetId)
	{
		std::unordered_map<uint32_t, BakeTarget>::iterator it = bakeTargets.find(bakeTargetId);
		assert(it != bakeTargets.end());
		/* Through BindFramebufferForDraw so it knows the window framebuffer has to be bound again after */
		Framebuffer framebuffer = { &it->second.gl_framebuffer, &it->second.size, true };
		BindFramebufferForDraw(framebuffer);
		return it->second;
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

bool sf::Renderer::Backend::Initialize(const Window& window, const Game::InitData& gameInitData)
{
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
	glBindBuffer(GL_UNIFORM_BUFFER, sharedGpuData_gl_ubo);
	glBufferData(GL_UNIFORM_BUFFER, sizeof(SharedGpuData), nullptr, GL_DYNAMIC_DRAW);
	sharedGpuDataUploaded = false;

	rendererUniformVector.resize(3);
	rendererUniformVector[(uint32_t)RendererUniformData::BrdfLUT] = &environmentData.lookupTexture;
	rendererUniformVector[(uint32_t)RendererUniformData::PrefilterMap] = &environmentData.prefilterCubemap;
	rendererUniformVector[(uint32_t)RendererUniformData::IrradianceMap] = &environmentData.irradianceCubemap;

	return true;
}

bool sf::Renderer::Backend::BeginFramebuffer(const Framebuffer& framebuffer)
{
	BindFramebufferForDraw(framebuffer);
	if (framebuffer.hasDepth)
		glEnable(GL_DEPTH_TEST);
	else
		glDisable(GL_DEPTH_TEST);
	return true;
}

void sf::Renderer::Backend::EndFramebuffer(const Framebuffer& framebuffer)
{
}

void sf::Renderer::Backend::SetViewport(const RenderTarget& renderTarget, const glm::uvec2& topLeft, const glm::uvec2& bottomRight)
{
	glm::uvec2 size = bottomRight - topLeft;
	glViewport(topLeft.x, topLeft.y, size.x, size.y);
	glScissor(topLeft.x, topLeft.y, size.x, size.y);
}

void sf::Renderer::Backend::Clear(const RenderTarget& renderTarget, bool clearDepth)
{
	glEnable(GL_SCISSOR_TEST);
	glClearColor(renderTarget.clearColor.r, renderTarget.clearColor.g, renderTarget.clearColor.b, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | (clearDepth ? GL_DEPTH_BUFFER_BIT : 0));
	glDisable(GL_SCISSOR_TEST);
}

bool sf::Renderer::Backend::CanMaskRenderTargets(const RenderTarget& renderTarget)
{
	return renderTarget.framebuffer.hasDepth;
}

void sf::Renderer::Backend::ClearStencil()
{
	/* The scissor set by SetViewport limits the clear to the bound render target */
	glEnable(GL_SCISSOR_TEST);
	glStencilMask(0xFF);
	glClearStencil(0);
	glClear(GL_STENCIL_BUFFER_BIT);
	glDisable(GL_SCISSOR_TEST);
}

void sf::Renderer::Backend::WriteStencilMask()
{
	glEnable(GL_SCISSOR_TEST);
	glStencilMask(0xFF);
	glClearStencil(1);
	glClear(GL_STENCIL_BUFFER_BIT);
	glClearStencil(0);
	glDisable(GL_SCISSOR_TEST);
}

void sf::Renderer::Backend::SetStencilMode(StencilMode stencilMode)
{
	if (stencilMode == StencilMode::None)
	{
		glDisable(GL_STENCIL_TEST);
		return;
	}
	/* Only draws where the stencil is 0, without changing it */
	glEnable(GL_STENCIL_TEST);
	glStencilFunc(GL_EQUAL, 0, 0xFF);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}

void sf::Renderer::Backend::BeginScreenSpace()
{
	/* Set by GlMaterial::Bind, sprites and vector shapes don't bind one */
	glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
}

glm::mat4 sf::Renderer::Backend::GetClipSpaceCorrection()
{
	return glm::mat4(1.0f);
}

void sf::Renderer::Backend::DrawSkybox(const glm::mat4& cameraView, const glm::mat4& cameraProjection)
{
	GlSkybox::Draw(cameraView, cameraProjection);
}

void sf::Renderer::Backend::DrawPiece(const PieceDraw& draw)
{
	GlMaterial* materialToUse = GetOrCreateMaterial(draw.material, { draw.meshData->vertexBufferLayout, draw.particleBufferLayout, draw.shaderPart });
	const MeshGpuData& gpuData = GetOrCreateMeshGpuData(draw.meshData);

	materialToUse->Bind(rendererUniformVector, materialTextures, draw.uniformOverrides, draw.impostorUniforms);
	if (draw.skeletonData != nullptr)
	{
		assert(skeletonSsbos.find(draw.skeletonData) != skeletonSsbos.end());
		materialToUse->shader->SetUniform1i("animate", draw.skeletonData->animate);
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, skeletonSsbos[draw.skeletonData]);
	}
	if (draw.particleSystemId != ~0u)
	{
		/* The particle buffer goes after the material's buffers */
		glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (uint32_t) draw.material->buffers.size(), particleSsbos.at(draw.particleSystemId));
		materialToUse->shader->SetUniform1f("PARTICLE_CYCLE_TIME", draw.particleCycleTime);
		materialToUse->shader->SetUniform1f("PARTICLE_LIFETIME", draw.particleLifetime);
	}
	SetDepthMode(draw.depthMode);

	glBindVertexArray(gpuData.gl_vao);
	BindSharedGpuData();
	GLenum primitive = GL_TRIANGLES;
	if (GetPipelineMaterial(*draw.material, draw.shaderPart).UsesTessellation())
	{
		glPatchParameteri(GL_PATCH_VERTICES, draw.material->tessPatchVertexCount);
		primitive = GL_PATCHES;
	}
	glDrawElementsInstanced(primitive, draw.drawEnd - draw.drawStart, GL_UNSIGNED_INT, (void*)(draw.drawStart * sizeof(uint32_t)), draw.instanceCount);

	if (draw.depthMode != DepthMode::Write)
		SetDepthMode(DepthMode::Write);
}

void sf::Renderer::Backend::DrawMeshShading(const Material* material)
{
	GlMaterial* materialToUse = GetOrCreateMaterial(material, {});
	materialToUse->Bind(rendererUniformVector, materialTextures);
	BindSharedGpuData();
	glDrawMeshTasksNV(0, material->meshWorkGroupCount);
}

void sf::Renderer::Backend::UpdateSkinningBuffer(const SkeletonData* skeletonData)
{
	if (skeletonSsbos.find(skeletonData) == skeletonSsbos.end()) // create skeleton ssbo if not there
	{
		uint32_t newSsbo;
		glGenBuffers(1, &newSsbo);
		skeletonSsbos[skeletonData] = newSsbo;
	}
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, skeletonSsbos[skeletonData]);
	glBufferData(GL_SHADER_STORAGE_BUFFER, skeletonData->GetBoneCount() * sizeof(Transform), skeletonData->GetSkinningTransformBuffer(), GL_DYNAMIC_DRAW);
}

void sf::Renderer::Backend::CreateParticleBuffer(uint32_t particleSystemId, const uint8_t* particles, uint32_t byteSize)
{
	uint32_t ssbo;
	glGenBuffers(1, &ssbo);
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
	glBufferData(GL_SHADER_STORAGE_BUFFER, byteSize, particles, GL_DYNAMIC_DRAW);
	particleSsbos[particleSystemId] = ssbo;
}

void sf::Renderer::Backend::UpdateParticleBuffer(uint32_t particleSystemId, const uint8_t* data, uint32_t byteOffset, uint32_t byteSize)
{
	glBindBuffer(GL_SHADER_STORAGE_BUFFER, particleSsbos.at(particleSystemId));
	glBufferSubData(GL_SHADER_STORAGE_BUFFER, byteOffset, byteSize, data);
}

void sf::Renderer::Backend::DestroyParticleBuffer(uint32_t particleSystemId)
{
	std::unordered_map<uint32_t, uint32_t>::iterator it = particleSsbos.find(particleSystemId);
	if (it == particleSsbos.end())
		return;
	glDeleteBuffers(1, &it->second);
	particleSsbos.erase(it);
}

void sf::Renderer::Backend::DrawBitmapQuad(const Bitmap* bitmap, const uint8_t* vertices, bool inWorld)
{
	if (!spriteShader.Initialized())
		CreateBitmapQuadGpuData();

	GlShader& shader = inWorld ? billboardShader : spriteShader;
	/* Mipmapped in world since billboards are usually seen smaller than the bitmap */
	std::unordered_map<const sf::Bitmap*, GlTexture>& textures = inWorld ? billboardTextures : spriteTextures;
	if (textures.find(bitmap) == textures.end())
		textures[bitmap].CreateFromBitmap(*bitmap, GlTexture::ClampToEdge, inWorld);

	shader.Bind();
	textures[bitmap].Bind(0);
	shader.SetUniform1i("bitmap", 0);
	if (inWorld)
	{
		/* Transparent, hidden behind closer geometry without writing depth */
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		glDisable(GL_CULL_FACE);
	}
	else
		glDisable(GL_DEPTH_TEST);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

	glBindVertexArray(bitmapQuad.gl_vao);
	glBindBuffer(GL_ARRAY_BUFFER, bitmapQuad.gl_vertexBuffer);
	glBufferSubData(GL_ARRAY_BUFFER, 0, 4 * GetQuadVertexLayout().GetSize(), vertices);
	BindSharedGpuData();
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	if (inWorld)
	{
		glDepthFunc(GL_LESS);
		glDepthMask(GL_TRUE);
	}
}

void sf::Renderer::Backend::DrawVectorGraphic(const VectorGraphic& vectorGraphic, const glm::vec2& topLeft, float scale, const glm::vec2& renderTargetSize)
{
	GlVector::DrawGraphic(vectorGraphic, topLeft, scale, renderTargetSize);
}

void sf::Renderer::Backend::DrawVectorGraphicInWorld(const VectorGraphic& vectorGraphic, const glm::vec3& topLeft, const glm::vec3& right, const glm::vec3& down,
	float pixelsPerUnit, const glm::mat4& worldToClip, const glm::vec2& renderTargetSize)
{
	GlVector::DrawGraphicInWorld(vectorGraphic, topLeft, right, down, pixelsPerUnit, worldToClip);
}

void sf::Renderer::Backend::DrawText(const Text& text, const glm::vec2& anchor, const glm::vec2& renderTargetSize)
{
	GlVector::DrawText(text, anchor, renderTargetSize);
}

void sf::Renderer::Backend::DrawDebugLines(const std::vector<Debug::LineVertex>& lines)
{
	if (lineMaterial.vertShaderFilePath.empty())
	{
		lineMaterial.vertShaderFilePath = "assets/shaders/drawLines.vert";
		lineMaterial.fragShaderFilePath = "assets/shaders/drawLines.frag";
		lineMaterial.isDoubleSided = true;
	}
	static const Buffer::Layout positionColorVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::Color
	});
	GlMaterial* material = GetOrCreateMaterial(&lineMaterial, { positionColorVertexLayout });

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
	material->Bind(rendererUniformVector, materialTextures);
	BindSharedGpuData();

	glBindVertexArray(debugLines_gl_vao);
	glBindBuffer(GL_ARRAY_BUFFER, debugLines_gl_vbo);
	glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(Debug::LineVertex), lines.data(), GL_DYNAMIC_DRAW);
	glDrawArrays(GL_LINES, 0, (GLsizei) lines.size());

	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnable(GL_DEPTH_TEST);
}

void sf::Renderer::Backend::BeginBakeDraw(uint32_t bakeTargetId, const glm::uvec2& viewportOffset, const glm::uvec2& viewportSize)
{
	BakeTarget& bakeTarget = BindBakeTarget(bakeTargetId);
	/* glViewport measures y from the bottom */
	glViewport(viewportOffset.x, bakeTarget.size.y - viewportOffset.y - viewportSize.y, viewportSize.x, viewportSize.y);
}

void sf::Renderer::Backend::EndBakeDraw()
{
}

bool sf::Renderer::Backend::InvalidateMeshData(const MeshData& meshData)
{
	std::unordered_map<const MeshData*, MeshGpuData>::iterator it = meshGpuData.find(&meshData);
	if (it == meshGpuData.end())
		return false;
	glDeleteBuffers(1, &it->second.gl_vertexBuffer);
	glDeleteBuffers(1, &it->second.gl_indexBuffer);
	glDeleteVertexArrays(1, &it->second.gl_vao);
	meshGpuData.erase(it);
	return true;
}

bool sf::Renderer::Backend::InvalidateSkeletonData(const SkeletonData& skeletonData)
{
	std::unordered_map<const SkeletonData*, uint32_t>::iterator it = skeletonSsbos.find(&skeletonData);
	if (it == skeletonSsbos.end())
		return false;
	glDeleteBuffers(1, &it->second);
	skeletonSsbos.erase(it);
	return true;
}

bool sf::Renderer::Backend::InvalidateMaterial(const Material& material)
{
	std::unordered_map<const Material*, std::unordered_map<uint64_t, GlMaterial*>>::iterator it = materials.find(&material);
	if (it == materials.end())
		return false;
	for (std::pair<const uint64_t, GlMaterial*>& p : it->second)
	{
		p.second->Delete();
		delete p.second;
	}
	materials.erase(it);
	return true;
}

bool sf::Renderer::Backend::InvalidateBitmap(const Bitmap& bitmap)
{
	bool found = false;
	for (std::unordered_map<const sf::Bitmap*, GlTexture>* textures : { &materialTextures, &spriteTextures, &billboardTextures })
	{
		std::unordered_map<const sf::Bitmap*, GlTexture>::iterator it = textures->find(&bitmap);
		if (it == textures->end())
			continue;
		it->second.Delete();
		textures->erase(it);
		found = true;
	}
	return found;
}

void sf::Renderer::Backend::Terminate()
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

	for (auto& pair : particleSsbos)
		glDeleteBuffers(1, &pair.second);
	particleSsbos.clear();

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

	if (spriteShader.Initialized())
	{
		glDeleteBuffers(1, &bitmapQuad.gl_vertexBuffer);
		glDeleteBuffers(1, &bitmapQuad.gl_indexBuffer);
		glDeleteVertexArrays(1, &bitmapQuad.gl_vao);
	}
	for (std::unordered_map<const sf::Bitmap*, GlTexture>* textures : { &materialTextures, &spriteTextures, &billboardTextures })
	{
		for (auto& pair : *textures)
			pair.second.Delete();
		textures->clear();
	}

	GlVector::Terminate();

	environmentData.envTexture.Delete();
	environmentData.envCubemap.Delete();
	environmentData.irradianceCubemap.Delete();
	environmentData.prefilterCubemap.Delete();
	environmentData.lookupTexture.Delete();
}

void sf::Renderer::BeginBake()
{
	frameFramebuffer = boundFramebuffer;
	glGetIntegerv(GL_VIEWPORT, frameViewport);
}

void sf::Renderer::EndBake()
{
	boundFramebuffer = frameFramebuffer;
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frameFramebuffer);
	glViewport(frameViewport[0], frameViewport[1], frameViewport[2], frameViewport[3]);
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

void sf::Renderer::InvalidateVectorGraphic(const VectorGraphic& vectorGraphic)
{
	GlVector::InvalidateGraphic(vectorGraphic);
}
