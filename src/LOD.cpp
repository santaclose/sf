#include "LOD.h"

#include <fstream>
#include <sstream>

bool sf::LODSpec::SaveToFile(const char* targetFile)
{
	std::ofstream file;
	file.open(targetFile, std::ios::trunc);
	if (!file)
		return false;

	/* The type first, then the config to generate the mesh for custom meshes, and the max distance */
	for (const LODSpecItem& lsi : items)
	{
		file << std::to_string((int) lsi.type) << " ";
		if (lsi.type == LODType::CustomMesh)
		{
			file << std::to_string(lsi.remeshRes) << " ";
			file << std::to_string(lsi.ratio) << " ";
			file << std::to_string(lsi.error) << " ";
		}
		file << std::to_string(lsi.maxDistance) << "\n";
	}

	file.close();
	return true;
}

bool sf::LODSpec::LoadFromFile(const char* targetFile)
{
	std::ifstream file;
	file.open(targetFile);
	if (!file)
		return false;

	items.clear();
	std::string line;
	while (std::getline(file, line))
	{
		if (line.length() == 0)
			continue;
		items.emplace_back();
		LODSpecItem& lsi = items.back();
		std::stringstream ss(line);
		int type;
		ss >> type;
		lsi.type = (LODType) type;
		if (lsi.type == LODType::CustomMesh)
		{
			ss >> lsi.remeshRes;
			ss >> lsi.ratio;
			ss >> lsi.error;
		}
		ss >> lsi.maxDistance;
		if (ss.fail() || type < (int) LODType::SourceMesh || type > (int) LODType::Impostor)
		{
			printf("[LOD] Invalid line in %s: %s\n", targetFile, line.c_str());
			items.clear();
			return false;
		}
	}

	file.close();
	return true;
}

const sf::MeshData& sf::LODGroup::GetMeshDataForLOD(uint32_t lod) const
{
	assert(lod < lods.size());
	/* Impostors and culled LODs aren't drawn from mesh data */
	assert(lods[lod].type == LODType::SourceMesh || lods[lod].type == LODType::CustomMesh);
	if (lods[lod].type == LODType::SourceMesh)
		return *sourceMesh;
	return *lods[lod].customMesh;
}

void sf::LODGroup::Create(const MeshData& meshData, const LODSpec& lodSpec)
{
	Destroy();

	printf("[LOD] Generating from mesh with %u primitives\n", meshData.indexCount / 3);
	sourceMesh = &meshData;

	uint32_t lodCount = lodSpec.items.size();
	assert(lodCount > 0);

	/* new will initialize the data to 0s */
	lodMeshes = new MeshData[lodCount];
	/* +1 for culling beyond the last max distance */
	lods.resize(lodCount + 1);
	lods[lodCount] = { LODType::Culled, 0.0f, nullptr };

	for (uint32_t i = 0; i < lodCount; i++)
	{
		const LODSpecItem& lsi = lodSpec.items[i];
		if (lsi.type != LODType::CustomMesh)
		{
			lods[i] = { lsi.type, lsi.maxDistance, nullptr };
			continue;
		}
		assert(lsi.ratio > 0.0f && lsi.ratio <= 1.0f);

		if (lsi.remeshRes < 4)
		{
			/* Nothing to generate */
			if (lsi.ratio == 1.0f)
			{
				lods[i] = { LODType::SourceMesh, lsi.maxDistance, nullptr };
				continue;
			}
			MeshProcessor::Decimate(meshData, lodMeshes[i], lsi.ratio, lsi.error);
		}
		else
		{
			MeshData temp;
			MeshProcessor::Remesh(meshData, temp, lsi.remeshRes);
			temp.ChangeVertexBufferLayout(meshData.vertexBufferLayout);
			if (lsi.ratio == 1.0f)
				lodMeshes[i] = temp;
			else
			{
				MeshProcessor::Decimate(temp, lodMeshes[i], lsi.ratio, lsi.error);
				/* vertex buffer starts belonging to lodMeshes[i] */
				lodMeshes[i].usesExternalVertexBuffer = false;
			}

			MeshProcessor::TransferVertexAttributesFromClosest(meshData, lodMeshes[i]);
		}
		lods[i] = { LODType::CustomMesh, lsi.maxDistance, &lodMeshes[i] };
	}

#ifdef SF_DEBUG
	for (uint32_t i = 0; i < lodCount + 1; i++)
	{
		if (lods[i].type == LODType::Impostor)
			printf("[LOD] LOD %u: impostor, %f max distance\n", i, lods[i].maxDistance);
		else if (lods[i].type == LODType::Culled)
			printf("[LOD] LOD %u: culled\n", i);
		else
			printf("[LOD] LOD %u: %u primitives, %f max distance\n", i, GetMeshDataForLOD(i).indexCount / 3, lods[i].maxDistance);
	}
#endif
}

void sf::LODGroup::Destroy()
{
	for (uint32_t i = 0; i < lods.size(); i++)
	{
		const LOD& lod = lods[i];
		if (lod.type == LODType::CustomMesh && lod.customMesh != nullptr)
			lod.customMesh->Destroy();
	}
	if (lodMeshes != nullptr)
		delete[] lodMeshes;

	lodMeshes = nullptr;
	sourceMesh = nullptr;
	lods.clear();
}