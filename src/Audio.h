#pragma once

#include <glm/glm.hpp>

#include <Scene/Entity.h>

namespace sf::Audio
{
	bool Initialize();
	void Terminate();
	/* Copies AudioSource and AudioListener transforms into the audio engine, call after the game update */
	void Tick(float deltaTime);

	/* Restarts from the beginning if already playing */
	void Play(Entity entity);
	void Stop(Entity entity);
	bool IsPlaying(Entity entity);

	/* Fire and forget sounds not attached to an entity */
	void PlayOneShot(const char* filePath, float volume = 1.0f);
	void PlayOneShot(const char* filePath, const glm::vec3& position, float volume = 1.0f);
}
