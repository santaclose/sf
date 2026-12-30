#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace sf::Random
{
	/* Only for the calling thread, each thread has its own generator */
	void SetSeed(uint32_t seed);
	float Float();
	/* From 0 to limit - 1 */
	int Int(int limit);
	glm::vec2 UnitVec2();
	glm::vec3 UnitVec3();
	glm::quat Rotation();

	glm::vec2 PointInCircle();
	glm::vec3 PointInSphere();
}