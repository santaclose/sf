#include "Scene.h"

#include "Entity.h"
#include <Components/Base.h>
#include <Components/Collider.h>

entt::registry& sf::Scene::GetRegistry()
{
	return registry;
}

sf::Scene::Scene()
{
	std::unordered_set<Scene*>& scenes = GetScenes();
	scenes.insert(this);
}

sf::Scene::~Scene()
{
	std::unordered_set<Scene*>& scenes = GetScenes();
	scenes.erase(this);
}

sf::Entity sf::Scene::CreateEntity()
{
	Entity entity = { registry.create(), this };
	auto& base = entity.AddComponent<Base>(entity);
	return entity;
}

void sf::Scene::DestroyEntity(Entity entity)
{
	if (const StaticCollider* staticCollider = registry.try_get<StaticCollider>(entity))
		collisionGrid.Remove(entity, staticCollider->worldBounds);
	registry.destroy(entity);
}

void sf::Scene::ToEntities(const std::vector<entt::entity>& handles, std::vector<Entity>& out)
{
	out.clear();
	for (entt::entity handle : handles)
		out.push_back({ handle, this });
}

void sf::Scene::QueryStaticColliders(const AAB& bounds, std::vector<Entity>& out)
{
	/* A buffer per thread so queries can run in parallel without allocating every time */
	thread_local std::vector<entt::entity> handles;
	collisionGrid.Query(bounds, handles);
	ToEntities(handles, out);
}

void sf::Scene::QueryStaticColliders(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, std::vector<Entity>& out)
{
	/* A buffer per thread so queries can run in parallel without allocating every time */
	thread_local std::vector<entt::entity> handles;
	collisionGrid.Query(origin, dir, maxDistance, handles);
	ToEntities(handles, out);
}

void sf::Scene::SetCollisionCellSize(float cellSize)
{
	collisionGrid.Clear();
	collisionGrid.SetCellSize(cellSize);
	registry.view<StaticCollider>().each([&](entt::entity entity, const StaticCollider& staticCollider) {
		collisionGrid.Insert(entity, staticCollider.worldBounds);
	});
}

std::unordered_set<sf::Scene*>& sf::Scene::GetScenes()
{
	static std::unordered_set<Scene*> instances;
	return instances;
}