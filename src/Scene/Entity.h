#pragma once

#include <entt.hpp>
#include <vector>
#include <unordered_map>

#include "Scene.h"

namespace sf {

	class Entity
	{
	private:
		entt::entity entityHandle{ entt::null };
		Scene* scene = nullptr;
		// static void (*OnComponentAddCallback)(Entity);

	public:
		Entity() = default;
		Entity(entt::entity handle, Scene* scene);
		Entity(const Entity& other) = default;

		// static void SetOnComponentAddCallback(void (*callback)(Entity))
		// {
			// OnComponentAddCallback = callback;
		// }

		bool IsEnabled();
		void SetEnabled(bool value);
		/* Adds the collider to the scene's collision grid, call it once the Collider and Transform are final. The
		entity must not move after, DestroyEntity removes it */
		void MakeStatic();
		inline Scene* GetScene() const { return scene; }

		template<typename T, typename... Args>
		T& AddComponent(Args&&... args)
		{
			assert(!HasComponent<T>());
			T& component = scene->GetRegistry().emplace<T>(entityHandle, std::forward<Args>(args)...);

			// if (OnComponentAddCallback != nullptr)
				// OnComponentAddCallback(*this);

			return component;
		}

		template<typename T>
		T& GetComponent()
		{
			assert(HasComponent<T>());
			return scene->GetRegistry().get<T>(entityHandle);
		}

		template<typename T>
		bool HasComponent()
		{
			return scene->GetRegistry().try_get<T>(entityHandle);
		}

		template<typename T>
		void RemoveComponent()
		{
			assert(HasComponent<T>());
			scene->GetRegistry().remove<T>(entityHandle);
		}

		operator bool() const { return entityHandle != entt::null; }
		operator entt::entity() const { return entityHandle; }
		operator uint32_t() const { return (uint32_t)entityHandle; }

		bool operator==(const Entity& other) const
		{
			return entityHandle == other.entityHandle && scene == other.scene;
		}

		bool operator!=(const Entity& other) const
		{
			return !(*this == other);
		}
	};

}