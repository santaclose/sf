#include <assets/shaders/particle.h>
#include <assets/shaders/quaternion.h>

layout(location = 0) out vec2 particleUV;
layout(location = 1) out float particleOpacity;

#include <assets/shaders/shared.h>

uniform float PARTICLE_CYCLE_TIME;
uniform float PARTICLE_LIFETIME;

void main()
{
	vec4 particleRotation = PARTICLES_LOAD_ROTATION;
	vec3 particlePosition = PARTICLES_LOAD_POSITION;
	float particleScale = PARTICLES_LOAD_SCALE;
	float particleSpawnTime = PARTICLES_LOAD_SPAWN_TIME;
	float particleTimeAlive = PARTICLE_TIME_ALIVE(particleSpawnTime);

	float timeRatio = particleTimeAlive / PARTICLE_LIFETIME;

	particleOpacity = 1.0 - timeRatio;
	particleOpacity *= 0.2f;
	particleUV = VA_UV;

	gl_Position = GetCameraMatrix() * vec4(particlePosition + QuatRotateVector(particleRotation, VA_Position * particleScale), 1.0);
}