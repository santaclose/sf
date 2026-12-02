#pragma once

#include <Material.h>
#include <MeshData.h>
#include <Components/Transform.h>
#include <glm/glm.hpp>

namespace sf
{
	struct ParticleSystem
	{
		Buffer::Layout particleBufferLayout = Buffer::Layout({ Buffer::Component::Position, Buffer::Component::Rotation, Buffer::Component::Scale, Buffer::Component::SpawnTime });
		const MeshData* meshData = nullptr;
		const Material* material = nullptr;
		uint32_t particleCount = 16U;
		float timeBetweenEmissions = 0.1f;
		uint32_t particlesPerEmission = 1U;
		bool emit = true;

		/* Called for each emitted particle with its data in the particle buffer, laid out as particleBufferLayout.
		The emitter's position, rotation and scale and the spawn time are already written for the components the layout has */
		void(*onEmit)(uint8_t* particle) = nullptr;

		/* Identifies the system's GPU data in the renderers, components aren't copied so each system keeps its own */
		uint32_t id;

		inline ParticleSystem(const MeshData* meshData, const Material* material, Buffer::Layout particleBufferLayout = Buffer::Layout(0u))
		{
			this->meshData = meshData;
			this->material = material;
			this->particleBufferLayout = particleBufferLayout;
			static uint32_t nextId = 0;
			this->id = nextId++;
		}
		inline bool IsDynamic() const { return particleBufferLayout.bitmask != 0u; }
	};
}