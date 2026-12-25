#include "Impostor.h"

#include <vector>

#include <Material.h>
#include <Components/Camera.h>
#include <Components/Transform.h>
#include <Renderer/Renderer.h>

namespace sf
{
	namespace
	{
		/* Gives each texel the albedo doesn't fully cover the depth of the closest fully covered texel in its frame,
		spreading one texel at a time, so impostor.frag's parallax doesn't jump where the silhouette ends.
		Partly covered texels are refilled too: the bake's multisampling averages their depth with the cleared 1, so
		along an aliased edge it alternates between the surface's and much further back, and the spreading copies that
		outwards as stripes the parallax then shifts the object into */
		void FillEmptyDepth(const Bitmap& albedoAtlas, Bitmap& normalDepthAtlas, uint32_t frameSize)
		{
			uint32_t width = albedoAtlas.width;
			uint32_t height = albedoAtlas.height;
			std::vector<uint8_t> filled(width * height, 0);
			std::vector<uint32_t> queue;
			queue.reserve(width * height);
			/* Every sample covered, with some room for rounding in the resolve */
			const uint8_t fullCoverage = 254;
			for (uint32_t i = 0; i < width * height; i++)
			{
				if (albedoAtlas.buffer[i * 4 + 3] < fullCoverage)
					continue;
				filled[i] = 1;
				queue.push_back(i);
			}
			for (size_t next = 0; next < queue.size(); next++)
			{
				uint32_t i = queue[next];
				uint32_t x = i % width;
				uint32_t y = i / width;
				glm::ivec2 neighbors[4] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
				for (const glm::ivec2& offset : neighbors)
				{
					int32_t nx = (int32_t) x + offset.x;
					int32_t ny = (int32_t) y + offset.y;
					if (nx < 0 || ny < 0 || nx >= (int32_t) width || ny >= (int32_t) height)
						continue;
					/* Frames don't spread into each other */
					if ((uint32_t) nx / frameSize != x / frameSize || (uint32_t) ny / frameSize != y / frameSize)
						continue;
					uint32_t n = (uint32_t) ny * width + (uint32_t) nx;
					if (filled[n])
						continue;
					filled[n] = 1;
					normalDepthAtlas.buffer[n * 4 + 3] = normalDepthAtlas.buffer[i * 4 + 3];
					queue.push_back(n);
				}
			}
		}
	}
}

void sf::Impostor::Bake(const Mesh& mesh)
{
	static Material normalDepthMaterial;
	if (normalDepthMaterial.vertShaderFilePath.empty())
	{
		normalDepthMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		normalDepthMaterial.fragShaderFilePath = "assets/shaders/impostorNormalDepth.frag";
		/* It only draws where the color pass left depth, whichever side was facing the camera */
		normalDepthMaterial.isDoubleSided = true;
	}

	const Sphere& boundingSphere = mesh.GetBoundingSphere();
	uint32_t atlasSize = framesPerSide * frameSize;

	/* Spans the bounding sphere so its depth goes from 0 at the front to 1 at the back */
	Camera camera;
	camera.perspective = false;
	camera.orthographicScale = boundingSphere.radius * 2.0f;
	camera.nearClippingPlane = boundingSphere.radius;
	camera.farClippingPlane = boundingSphere.radius * 3.0f;

	uint32_t bakeTarget = Renderer::CreateBakeTarget(glm::uvec2(atlasSize, atlasSize));
	bool hasImpostorPart = GetShadingMaterial(mesh) != nullptr;
	auto drawFrames = [&](const Material* materialOverride, bool matchDepth, bool skipImpostorPart)
	{
		for (uint32_t y = 0; y < framesPerSide; y++)
		{
			for (uint32_t x = 0; x < framesPerSide; x++)
			{
				glm::vec3 frameDirection = GetFrameDirection(x, y);
				Transform cameraTransform;
				cameraTransform.position = boundingSphere.center + frameDirection * boundingSphere.radius * 2.0f;
				cameraTransform.LookAt(boundingSphere.center, GetFrameUp(frameDirection));
				/* Viewports are measured from the top, frame rows from the bottom of the bitmap */
				glm::uvec2 viewportOffset(x * frameSize, atlasSize - (y + 1) * frameSize);
				Renderer::DrawBakeMesh(bakeTarget, viewportOffset, glm::uvec2(frameSize, frameSize),
					camera, cameraTransform, mesh, Transform(), materialOverride, matchDepth, skipImpostorPart);
			}
		}
	};

	Renderer::BeginBake();
	Renderer::ClearBakeTarget(bakeTarget, glm::vec4(0.0f));
	drawFrames(nullptr, false, hasImpostorPart);
	Renderer::EndBake();
	Renderer::ReadBakeTarget(bakeTarget, albedoAtlas);
	/* Matches the alpha cutoff in impostor.frag so distant impostors don't thin out */
	albedoAtlas.alphaCoverageThreshold = alphaCutoff;
	albedoAtlas.hasPremultipliedAlpha = true;

	/* The depth of the color pass is kept, so alpha tested cutouts stay */
	Renderer::BeginBake();
	Renderer::ClearBakeTarget(bakeTarget, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f), false);
	drawFrames(&normalDepthMaterial, true, false);
	Renderer::EndBake();
	Renderer::ReadBakeTarget(bakeTarget, normalDepthAtlas);
	FillEmptyDepth(albedoAtlas, normalDepthAtlas, frameSize);

	Renderer::DestroyBakeTarget(bakeTarget);
}

void sf::Impostor::Destroy()
{
	albedoAtlas.Destroy();
	normalDepthAtlas.Destroy();
}

bool sf::Impostor::SaveToFile(const std::string& basePath)
{
	return albedoAtlas.SaveToFile((basePath + ".albedo.bitmap").c_str()) &&
		normalDepthAtlas.SaveToFile((basePath + ".normalDepth.bitmap").c_str());
}

bool sf::Impostor::LoadFromFile(const std::string& basePath)
{
	Destroy();
	if (albedoAtlas.LoadFromFile((basePath + ".albedo.bitmap").c_str()) &&
		normalDepthAtlas.LoadFromFile((basePath + ".normalDepth.bitmap").c_str()))
	{
		albedoAtlas.alphaCoverageThreshold = alphaCutoff;
		albedoAtlas.hasPremultipliedAlpha = true;
		return true;
	}
	Destroy();
	return false;
}

void sf::Impostor::SetUpUniforms(std::unordered_map<std::string, Uniform>& uniforms, const glm::vec3* boundingSphereCenter, float boundingSphereRadius) const
{
	uniforms["albedoAtlas"] = { DataType::bitmap, &albedoAtlas };
	uniforms["normalDepthAtlas"] = { DataType::bitmap, &normalDepthAtlas };
	uniforms["framesPerSide"].dataType = DataType::f32;
	uniforms["framesPerSide"].data.f32 = (float) framesPerSide;
	uniforms["hemisphere"].dataType = DataType::b;
	uniforms["hemisphere"].data.u32 = hemisphere ? 1 : 0;
	uniforms["boundingSphereCenter"] = { DataType::vec3f32, boundingSphereCenter };
	uniforms["boundingSphereRadius"].dataType = DataType::f32;
	uniforms["boundingSphereRadius"].data.f32 = boundingSphereRadius;
	uniforms["alphaCutoff"].dataType = DataType::f32;
	uniforms["alphaCutoff"].data.f32 = alphaCutoff;
}

const sf::Material* sf::Impostor::GetShadingMaterial(const Mesh& mesh)
{
	const Material* material = mesh.materials[0];
	for (const Material* pieceMaterial : mesh.materials)
		if (pieceMaterial != material)
			return nullptr;
	return material;
}

glm::vec3 sf::Impostor::GetFrameDirection(uint32_t frameX, uint32_t frameY) const
{
	/* From -1 to 1, the first and last frames are on the grid's border */
	glm::vec2 p = glm::vec2((float) frameX, (float) frameY) / (float) (framesPerSide - 1) * 2.0f - 1.0f;
	glm::vec3 direction;
	if (hemisphere)
	{
		/* The grid rotated 45 degrees is the top half of the octahedron */
		glm::vec2 t = glm::vec2(p.x + p.y, p.x - p.y) * 0.5f;
		direction = glm::vec3(t.x, 1.0f - glm::abs(t.x) - glm::abs(t.y), t.y);
	}
	else
	{
		direction = glm::vec3(p.x, 1.0f - glm::abs(p.x) - glm::abs(p.y), p.y);
		/* The grid's corners fold under to the bottom half */
		if (direction.y < 0.0f)
		{
			float x = (1.0f - glm::abs(direction.z)) * (direction.x >= 0.0f ? 1.0f : -1.0f);
			float z = (1.0f - glm::abs(direction.x)) * (direction.z >= 0.0f ? 1.0f : -1.0f);
			direction.x = x;
			direction.z = z;
		}
	}
	return glm::normalize(direction);
}

glm::vec3 sf::Impostor::GetFrameUp(const glm::vec3& frameDirection)
{
	glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f) - frameDirection * frameDirection.y;
	if (glm::length(up) < 1e-3f)
		return glm::vec3(0.0f, 0.0f, -1.0f);
	return glm::normalize(up);
}
