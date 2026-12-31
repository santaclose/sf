#pragma once

#include <vector>
#include <utility>
#include <functional>

#include <MeshData.h>
#include <Bitmap.h>
#include <VoxelVolumeData.h>

namespace sf {

	struct VertexAmbientOcclusionBakerConfig
	{
		int rayCount = 2000;
		/* Rays are also blocked by an infinite horizontal plane at the bottom of the voxel volume, or of the mesh without one.
		For things that stand on a floor the bake doesn't include */
		bool bottomPlane = false;
		float rayOriginOffset = 0.001f;
		float denoiseWeight = 0.2f;
		int denoisePasses = 2;
		/* Replaces the ones below with values that suit what's being baked */
		bool autoConfigure = true;
			float rayDistance = 5.0f;
			float falloff = 6.0f;
	};

	class AmbientOcclusion {
	public:
		/* Brightness from whether each ray hit and how far, shared by every baker so they shade alike */
		static float ComputeOcclusion(const std::vector<std::pair<bool, float>>& rayResults, float maxDistance, float falloff);
		static void ComputeVertexAmbientOcclusion(MeshData& mesh, const VoxelVolumeData* voxelVolume = nullptr, const VertexAmbientOcclusionBakerConfig* config = nullptr);
		static void AmbientOcclusionBitmapFromVoxelVolume(const VoxelVolumeData& voxelVolume, Bitmap& bitmap, const VertexAmbientOcclusionBakerConfig* config = nullptr);
		/* Blends each pixel of a u8 single channel bitmap, 2D or 3D, with its neighbors along each axis.
		If canBlend is given, a pixel only blends with the neighbors it returns true for */
		static void DenoiseBitmap(Bitmap& bitmap, int passes, float weight, const std::function<bool(const glm::uvec3&, const glm::uvec3&)>& canBlend = nullptr);
		/* Gives solid voxels the average of the open voxels around them. Rays from inside a wall are blocked right away, so they
		bake almost black, and filtering would blend that in next to every wall */
		static void FillSolidVoxels(const VoxelVolumeData& voxelVolume, Bitmap& bitmap);
	};
}
