#include "Entity.h"

#include <Components/Base.h>
#include <Components/Collider.h>
#include <EntityIntersect.h>

// void (*sf::Entity::OnComponentAddCallback)(Entity) = nullptr;

sf::Entity::Entity(entt::entity handle, Scene* scene)
{
	entityHandle = handle;
	this->scene = scene;
}

bool sf::Entity::IsEnabled()
{
	return scene->GetRegistry().get<Base>(entityHandle).isEntityEnabled;
}

void sf::Entity::SetEnabled(bool value)
{
	scene->GetRegistry().get<Base>(entityHandle).isEntityEnabled = value;
}

void sf::Entity::MakeStatic()
{
	assert(HasComponent<Collider>() && HasComponent<Transform>());
	assert(!HasComponent<StaticCollider>());
	AAB worldBounds = EntityIntersect::GetWorldBounds(*this);
	scene->collisionGrid.Insert(entityHandle, worldBounds);
	AddComponent<StaticCollider>().worldBounds = worldBounds;
}
