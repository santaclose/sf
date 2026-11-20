#include "Entity.h"

#include <Components/Base.h>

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
