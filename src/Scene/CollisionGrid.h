#pragma once

#include <entt.hpp>
#include <unordered_map>
#include <vector>

#include <Geometry/Shapes.h>

namespace sf {

	/* World split in cubic cells of cellSize, each holding the entities whose bounds overlap it. Only cells with
	something in them are stored, so the world can be any size. An entity can be in many cells, queries return it once */
	class CollisionGrid
	{
	public:
		inline float GetCellSize() const { return cellSize; }
		/* Doesn't move what's already inserted, clear first */
		void SetCellSize(float cellSize);

		void Insert(entt::entity entity, const AAB& worldBounds);
		/* worldBounds must be the ones the entity was inserted with */
		void Remove(entt::entity entity, const AAB& worldBounds);
		void Clear();

		/* Entities in the cells overlapping bounds */
		void Query(const AAB& bounds, std::vector<entt::entity>& out) const;
		/* Entities in the cells the ray goes through until maxDistance, dir is normalized */
		void Query(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, std::vector<entt::entity>& out) const;

	private:
		glm::ivec3 GetCell(const glm::vec3& point) const;
		void AddCellEntities(const glm::ivec3& cell, std::vector<entt::entity>& out) const;

		float cellSize = 8.0f;
		std::unordered_map<uint64_t, std::vector<entt::entity>> cells;
	};

}
