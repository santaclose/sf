#include "Audio.h"

#include <cassert>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <miniaudio.h>

#include <Scene/Scene.h>
#include <Components/Base.h>
#include <Components/Transform.h>
#include <Components/AudioSource.h>
#include <Components/AudioListener.h>

namespace sf::Audio
{
	namespace
	{
		/* ma_sound points into itself, so it can't live in a component that entt moves around */
		struct Voice
		{
			std::unique_ptr<ma_sound> sound;
			std::string filePath;
			glm::vec3 lastPosition;
			bool hasLastPosition = false;
			bool pausedByDisabledEntity = false;
		};

		struct AudioState
		{
			ma_engine engine;
			std::unordered_map<entt::registry*, std::unordered_map<entt::entity, Voice>> voices;
			std::unordered_set<entt::registry*> connectedRegistries;
			std::vector<std::unique_ptr<ma_sound>> oneShots;
			glm::vec3 lastListenerPosition;
			bool hasLastListenerPosition = false;
		};
		AudioState* state = nullptr;

		void DestroyVoice(Voice& voice)
		{
			if (voice.sound)
				ma_sound_uninit(voice.sound.get());
			voice.sound.reset();
		}

		void OnAudioSourceDestroyed(entt::registry& registry, entt::entity entity)
		{
			if (state == nullptr)
				return;
			std::unordered_map<entt::registry*, std::unordered_map<entt::entity, Voice>>::iterator registryIt = state->voices.find(&registry);
			if (registryIt == state->voices.end())
				return;
			std::unordered_map<entt::entity, Voice>::iterator voiceIt = registryIt->second.find(entity);
			if (voiceIt == registryIt->second.end())
				return;
			DestroyVoice(voiceIt->second);
			registryIt->second.erase(voiceIt);
		}

		void ConnectRegistry(entt::registry& registry)
		{
			if (state->connectedRegistries.insert(&registry).second)
				registry.on_destroy<AudioSource>().connect<&OnAudioSourceDestroyed>();
		}

		/* Loads the sound the first time and whenever the file changes, a failed load is only retried with another path */
		Voice* GetVoice(entt::registry& registry, entt::entity entity, const AudioSource& source, bool* created = nullptr)
		{
			ConnectRegistry(registry);
			Voice& voice = state->voices[&registry][entity];
			std::string filePath = source.filePath != nullptr ? source.filePath : "";
			if (voice.filePath == filePath)
				return voice.sound ? &voice : nullptr;

			DestroyVoice(voice);
			voice.filePath = filePath;
			voice.hasLastPosition = false;
			if (filePath.empty())
				return nullptr;
			std::unique_ptr<ma_sound> sound = std::make_unique<ma_sound>();
			ma_uint32 flags = source.stream ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE;
			if (ma_sound_init_from_file(&state->engine, filePath.c_str(), flags, nullptr, nullptr, sound.get()) != MA_SUCCESS)
			{
				std::cout << "[Audio] Could not load " << filePath << std::endl;
				return nullptr;
			}
			voice.sound = std::move(sound);
			if (created != nullptr)
				*created = true;
			return &voice;
		}

		void ApplySource(Voice& voice, const AudioSource& source, const Transform* transform, float deltaTime)
		{
			ma_sound* sound = voice.sound.get();
			ma_sound_set_volume(sound, source.volume);
			ma_sound_set_pitch(sound, source.pitch);
			ma_sound_set_looping(sound, source.loop);
			ma_sound_set_spatialization_enabled(sound, source.spatial && transform != nullptr);
			ma_sound_set_min_distance(sound, source.minDistance);
			ma_sound_set_max_distance(sound, source.maxDistance);
			ma_sound_set_rolloff(sound, source.rolloff);
			ma_sound_set_doppler_factor(sound, source.dopplerFactor);
			if (transform == nullptr)
				return;
			ma_sound_set_position(sound, transform->position.x, transform->position.y, transform->position.z);
			glm::vec3 velocity = voice.hasLastPosition && deltaTime > 0.0f ? (transform->position - voice.lastPosition) / deltaTime : glm::vec3(0.0f);
			ma_sound_set_velocity(sound, velocity.x, velocity.y, velocity.z);
			voice.lastPosition = transform->position;
			voice.hasLastPosition = true;
		}

		void UpdateListener(entt::registry& registry, float deltaTime)
		{
			entt::view<entt::get_t<AudioListener, Transform>> view = registry.view<AudioListener, Transform>();
			for (entt::entity entity : view)
			{
				if (!registry.get<Base>(entity).isEntityEnabled)
					continue;
				const Transform& transform = view.get<Transform>(entity);
				ma_engine_set_volume(&state->engine, view.get<AudioListener>(entity).volume);
				glm::vec3 forward = transform.Forward();
				glm::vec3 up = transform.Up();
				glm::vec3 velocity = state->hasLastListenerPosition && deltaTime > 0.0f ? (transform.position - state->lastListenerPosition) / deltaTime : glm::vec3(0.0f);
				ma_engine_listener_set_position(&state->engine, 0, transform.position.x, transform.position.y, transform.position.z);
				ma_engine_listener_set_direction(&state->engine, 0, forward.x, forward.y, forward.z);
				ma_engine_listener_set_world_up(&state->engine, 0, up.x, up.y, up.z);
				ma_engine_listener_set_velocity(&state->engine, 0, velocity.x, velocity.y, velocity.z);
				state->lastListenerPosition = transform.position;
				state->hasLastListenerPosition = true;
				return;
			}
		}

		void StartOneShot(const char* filePath, const glm::vec3* position, float volume)
		{
			if (state == nullptr || filePath == nullptr)
				return;
			std::unique_ptr<ma_sound> sound = std::make_unique<ma_sound>();
			/* The resource manager keeps decoded files, so playing the same one again doesn't decode it again */
			if (ma_sound_init_from_file(&state->engine, filePath, MA_SOUND_FLAG_DECODE, nullptr, nullptr, sound.get()) != MA_SUCCESS)
			{
				std::cout << "[Audio] Could not load " << filePath << std::endl;
				return;
			}
			ma_sound_set_volume(sound.get(), volume);
			ma_sound_set_spatialization_enabled(sound.get(), position != nullptr);
			if (position != nullptr)
				ma_sound_set_position(sound.get(), position->x, position->y, position->z);
			ma_sound_start(sound.get());
			state->oneShots.push_back(std::move(sound));
		}
	}
}

bool sf::Audio::Initialize()
{
	assert(state == nullptr);
	state = new AudioState();
	if (ma_engine_init(nullptr, &state->engine) != MA_SUCCESS)
	{
		std::cout << "[Audio] Could not initialize audio engine, sounds are disabled" << std::endl;
		delete state;
		state = nullptr;
		return false;
	}
	std::cout << "[Audio] Output: " << ma_engine_get_device(&state->engine)->playback.name << std::endl;
	return true;
}

void sf::Audio::Terminate()
{
	if (state == nullptr)
		return;
	for (std::pair<entt::registry* const, std::unordered_map<entt::entity, Voice>>& registryVoices : state->voices)
		for (std::pair<const entt::entity, Voice>& entityVoice : registryVoices.second)
			DestroyVoice(entityVoice.second);
	for (std::unique_ptr<ma_sound>& sound : state->oneShots)
		ma_sound_uninit(sound.get());
	for (Scene* scene : Scene::GetScenes())
		if (state->connectedRegistries.count(&scene->GetRegistry()) > 0)
			scene->GetRegistry().on_destroy<AudioSource>().disconnect<&OnAudioSourceDestroyed>();
	ma_engine_uninit(&state->engine);
	delete state;
	state = nullptr;
}

void sf::Audio::Tick(float deltaTime)
{
	if (state == nullptr)
		return;

	/* Forget scenes that were destroyed, their registries can't be touched anymore */
	std::unordered_set<entt::registry*> liveRegistries;
	for (Scene* scene : Scene::GetScenes())
		liveRegistries.insert(&scene->GetRegistry());
	for (std::unordered_map<entt::registry*, std::unordered_map<entt::entity, Voice>>::iterator it = state->voices.begin(); it != state->voices.end();)
	{
		if (liveRegistries.count(it->first) > 0)
		{
			it++;
			continue;
		}
		for (std::pair<const entt::entity, Voice>& entityVoice : it->second)
			DestroyVoice(entityVoice.second);
		state->connectedRegistries.erase(it->first);
		it = state->voices.erase(it);
	}

	for (Scene* scene : Scene::GetScenes())
	{
		entt::registry& registry = scene->GetRegistry();
		UpdateListener(registry, deltaTime);

		entt::view<entt::get_t<AudioSource>> view = registry.view<AudioSource>();
		for (entt::entity entity : view)
		{
			const AudioSource& source = view.get<AudioSource>(entity);
			bool newSound = false;
			Voice* voice = GetVoice(registry, entity, source, &newSound);
			if (voice == nullptr)
				continue;
			ApplySource(*voice, source, registry.try_get<Transform>(entity), deltaTime);

			/* Disabled entities pause their sound and resume it when enabled again */
			bool enabled = registry.get<Base>(entity).isEntityEnabled;
			if (!enabled && ma_sound_is_playing(voice->sound.get()))
			{
				ma_sound_stop(voice->sound.get());
				voice->pausedByDisabledEntity = true;
			}
			else if (enabled && voice->pausedByDisabledEntity)
			{
				ma_sound_start(voice->sound.get());
				voice->pausedByDisabledEntity = false;
			}
			else if (enabled && newSound && source.playOnStart)
				ma_sound_start(voice->sound.get());
		}
	}

	for (uint32_t i = 0; i < state->oneShots.size();)
	{
		if (!ma_sound_at_end(state->oneShots[i].get()))
		{
			i++;
			continue;
		}
		ma_sound_uninit(state->oneShots[i].get());
		state->oneShots.erase(state->oneShots.begin() + i);
	}
}

void sf::Audio::Play(Entity entity)
{
	if (state == nullptr)
		return;
	entt::registry& registry = entity.GetScene()->GetRegistry();
	const AudioSource* source = registry.try_get<AudioSource>(entity);
	assert(source != nullptr);
	Voice* voice = GetVoice(registry, entity, *source);
	if (voice == nullptr)
		return;
	/* Settings and position before starting, otherwise the first few milliseconds use the old ones */
	ApplySource(*voice, *source, registry.try_get<Transform>(entity), 0.0f);
	ma_sound_seek_to_pcm_frame(voice->sound.get(), 0);
	ma_sound_start(voice->sound.get());
	voice->pausedByDisabledEntity = false;
}

void sf::Audio::Stop(Entity entity)
{
	if (state == nullptr)
		return;
	entt::registry& registry = entity.GetScene()->GetRegistry();
	std::unordered_map<entt::entity, Voice>& registryVoices = state->voices[&registry];
	std::unordered_map<entt::entity, Voice>::iterator it = registryVoices.find(entity);
	if (it == registryVoices.end() || !it->second.sound)
		return;
	ma_sound_stop(it->second.sound.get());
	ma_sound_seek_to_pcm_frame(it->second.sound.get(), 0);
	it->second.pausedByDisabledEntity = false;
}

bool sf::Audio::IsPlaying(Entity entity)
{
	if (state == nullptr)
		return false;
	entt::registry& registry = entity.GetScene()->GetRegistry();
	std::unordered_map<entt::entity, Voice>& registryVoices = state->voices[&registry];
	std::unordered_map<entt::entity, Voice>::iterator it = registryVoices.find(entity);
	return it != registryVoices.end() && it->second.sound && ma_sound_is_playing(it->second.sound.get());
}

void sf::Audio::PlayOneShot(const char* filePath, float volume)
{
	StartOneShot(filePath, nullptr, volume);
}

void sf::Audio::PlayOneShot(const char* filePath, const glm::vec3& position, float volume)
{
	StartOneShot(filePath, &position, volume);
}
