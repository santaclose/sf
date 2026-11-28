#pragma once

#include <vector>
#include <string>

#include <MeshData.h>
#include <Bitmap.h>
#include <SkeletonData.h>

namespace sf::GltfImporter {

	int Load(const std::string& filePath);
	void Destroy(int id);

	bool GenerateMeshData(int id, Buffer::Layout vertexLayout, MeshData& meshData);
	bool GenerateSkinnedMeshData(int id, Buffer::Layout vertexLayout, MeshData& meshData, SkeletonData& skeleton, int index = 0);
	bool GenerateBitmap(int id, int index, Bitmap& bitmap);
}