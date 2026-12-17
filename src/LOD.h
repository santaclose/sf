#pragma once

#include <MeshProcessor.h>
#include <vector>

namespace sf
{
	/* Impostor LODs are baked by the renderer the first time one is drawn, from that mesh and its materials */
	enum class LODType
	{
		SourceMesh = 0,
		CustomMesh = 1,
		Impostor = 2,
		Culled = 3 /* only appended by LODGroup::Create, not valid in a LODSpec */
	};

	struct LODSpecItem
	{
		LODType type;
		uint32_t remeshRes = 0; /* 0 for no remesh, greater than 4 for remesh */
		float ratio;
		float error = 1e-2f;
		float maxDistance;
	};

	struct LODSpec
	{
		std::vector<LODSpecItem> items;
		inline uint32_t Count() { return items.size(); }
		inline void Clear() { items.clear(); }
		inline void Push(const LODSpecItem& lsi) { items.push_back(lsi); }
		bool SaveToFile(const char* targetFile);
		bool LoadFromFile(const char* targetFile);
	};

	struct LOD
	{
		LODType type;
		float maxDistance;
		MeshData* customMesh; /* only used for CustomMesh type */
	};

	struct LODGroup
	{
		const MeshData* sourceMesh = nullptr;
		std::vector<LOD> lods;
		MeshData* lodMeshes = nullptr;

		inline uint32_t GetLODCount() const
		{
			return lods.size();
		}

		inline uint32_t SelectLOD(float camDistance2) const
		{
			for (uint32_t i = 0; i < lods.size(); i++)
			{
				if (camDistance2 < lods[i].maxDistance * lods[i].maxDistance)
					return i;
			}
			return lods.size() - 1;
		}

		/* Only for LODs drawn from mesh data, check the type first */
		const MeshData& GetMeshDataForLOD(uint32_t lod) const;
		void Create(const MeshData& meshData, const LODSpec& lodSpec);
		void Destroy();
	};
}