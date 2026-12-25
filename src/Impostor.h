#pragma once

#include <string>
#include <unordered_map>
#include <glm/glm.hpp>

#include <Bitmap.h>
#include <Material.h>
#include <Components/Mesh.h>

namespace sf
{
	/* Pictures of a mesh taken from directions spread with an octahedral mapping, one frame per atlas cell.
	Frame (x, y) is in the cell whose bottom left texel is (x, y) * frameSize, bitmap rows go from the bottom,
	and it's taken from GetFrameDirection(x, y) with the camera's up as in GetFrameUp */
	struct Impostor
	{
		uint32_t framesPerSide = 8;
		uint32_t frameSize = 256;
		/* Frames only from above the horizon, for objects that aren't seen from below */
		bool hemisphere = true;
	/* Texels with less alpha than this aren't drawn */
	float alphaCutoff = 0.35f;

		/* u8 RGBA, what the mesh's own materials output, only from ImpostorBake if GetShadingMaterial isn't null */
		Bitmap albedoAtlas;
		/* u8 RGBA, object space normal in rgb and depth in a, from the front (0) to the back (1) of the bounding sphere.
		Texels the albedo doesn't cover have the depth of the closest covered one in their frame */
		Bitmap normalDepthAtlas;

		/* Call before the first frame or between frames, it waits for the GPU */
		void Bake(const Mesh& mesh);
		void Destroy();
		/* Writes basePath + ".albedo.bitmap" and basePath + ".normalDepth.bitmap" */
		bool SaveToFile(const std::string& basePath);
		bool LoadFromFile(const std::string& basePath);

		/* Sets the uniforms assets/shaders/impostor draws this with, they point into this.
		boundingSphereCenter is the object space center the frames were taken around, it has to stay valid */
		void SetUpUniforms(std::unordered_map<std::string, Uniform>& uniforms, const glm::vec3* boundingSphereCenter, float boundingSphereRadius) const;

		/* The material whose ImpostorDraw runs on the impostor instead of being baked. An impostor is a single quad,
		so it's null unless all the pieces have the same material */
		static const Material* GetShadingMaterial(const Mesh& mesh);

		/* Unit vector from the object towards the camera, frames on the grid's border are on the horizon when hemisphere is set */
		glm::vec3 GetFrameDirection(uint32_t frameX, uint32_t frameY) const;
		/* World up projected on the frame's view plane, or -z when the frame looks straight down or up */
		static glm::vec3 GetFrameUp(const glm::vec3& frameDirection);
	};
}
