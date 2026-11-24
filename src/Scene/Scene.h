#pragma once

#include <entt.hpp>
#include <unordered_set>
#include <vector>

#include "CollisionGrid.h"

namespace sf {

	class Entity;

	class Scene
	{
		friend Entity;

	public:
		entt::registry& GetRegistry();

		Scene();
		~Scene();

		Entity CreateEntity();

		/* Also removes it from the collision grid if it was made static */
		void DestroyEntity(Entity entity);

		/* Static colliders, added with Entity::MakeStatic, are found through the collision grid without checking
		every entity. The queries return the static colliders near the bounds or along the ray, which still need
		an exact test such as EntityIntersect::Intersect */
		void QueryStaticColliders(const AAB& bounds, std::vector<Entity>& out);
		void QueryStaticColliders(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, std::vector<Entity>& out);
		inline float GetCollisionCellSize() const { return collisionGrid.GetCellSize(); }

		/* Rebuilds the grid with every static collider */
		void SetCollisionCellSize(float cellSize);

		void SetRenderTargetVisibility(uint32_t value);
		uint32_t GetRenderTargetVisibility();

		static std::unordered_set<Scene*>& GetScenes();

	private:
		void ToEntities(const std::vector<entt::entity>& handles, std::vector<Entity>& out);

		entt::registry registry;
		CollisionGrid collisionGrid;
		/* Kept to not allocate on every query */
		std::vector<entt::entity> queryHandles;
	};

}