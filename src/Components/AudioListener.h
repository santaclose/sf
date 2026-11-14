#pragma once

namespace sf
{
	/* Spatial audio is heard from the first entity with this component and a Transform, usually the camera */
	struct AudioListener
	{
		float volume = 1.0f; // applies to every sound
	};
}
