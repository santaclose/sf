#pragma once

#include <MeshData.h>
#include <SkeletonData.h>
#include <Bitmap.h>
#include <VoxelVolumeData.h>
#include <string>
#include <Components/Transform.h>

namespace sf {

	class MeshProcessor {
	public:
		static void ComputeNormals(MeshData& mesh);
		static void ComputeTangentSpace(MeshData& mesh);
		static void GenerateGrid(Buffer::Layout vertexLayout, MeshData& meshData, uint32_t sizeX, uint32_t sizeY, uint32_t texResX, uint32_t texResY, float cellSize, bool useQuads = false);
		static void Decimate(const MeshData& inputMesh, MeshData& outputMesh, float ratio, float error);
		static void Remesh(const MeshData& inputMesh, MeshData& outputMesh, int resolution);
		static void TransformMesh(MeshData& mesh, const Transform& transform);
		static void TransformSkeleton(SkeletonData& skeleton, const Transform& transform);
		static void TransferVertexAttributesFromClosest(const MeshData& inputMesh, MeshData& outputMesh);
		static void TransferVertexAttributesInterpolatingBlendMatrix(const MeshData& inputMesh, MeshData& outputMesh, uint32_t maxVertices = 20);
	};
}