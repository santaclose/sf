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
		bool onlyCastRaysUpwards = false;
		float rayOriginOffset = 0.001f;
		float denoiseWeight = 0.2f;
		int denoisePasses = 2;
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
	};
}
