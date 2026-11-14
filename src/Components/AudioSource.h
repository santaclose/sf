#pragma once

namespace sf
{
	/* Plays a sound file at the entity's Transform, the sound itself lives in Audio.cpp */
	struct AudioSource
	{
		const char* filePath = nullptr;
		float volume = 1.0f;
		float pitch = 1.0f;
		bool loop = false;
		bool spatial = true;
		bool stream = false; // decode while playing instead of when loading, for long files like music
		bool playOnStart = false;

		/* Distance attenuation, inverse distance like OpenAL */
		float minDistance = 1.0f;
		float maxDistance = 1000.0f;
		float rolloff = 1.0f;
		float dopplerFactor = 1.0f;

		AudioSource() = default;
		inline AudioSource(const char* filePath, bool loop = false, bool playOnStart = false)
		{
			this->filePath = filePath;
			this->loop = loop;
			this->playOnStart = playOnStart;
		}
	};
}
