#include "Random.h"

#include <atomic>
#include <random>

#include <Math.hpp>

/* One generator per thread, so threads don't wait for each other like they do with rand(). Each one starts from a
different seed, otherwise every thread would get the same numbers */
static std::atomic<uint32_t> nextSeed{ 1u };
static thread_local std::mt19937 generator(nextSeed++);

void sf::Random::SetSeed(uint32_t seed)
{
	generator.seed(seed);
}

float sf::Random::Float()
{
	return std::uniform_real_distribution<float>(0.0f, 1.0f)(generator);
}

int sf::Random::Int(int limit)
{
	return std::uniform_int_distribution<int>(0, limit - 1)(generator);
}

glm::vec2 sf::Random::UnitVec2()
{
	glm::vec2 unitVec;
	float phi = sf::Random::Float() * Math::Pi * 2.0f;
	unitVec.x = glm::cos(phi);
	unitVec.y = glm::sin(phi);
	return unitVec;
}

glm::vec3 sf::Random::UnitVec3()
{
	glm::vec3 unitVec;
	float phi = sf::Random::Float() * Math::Pi * 2.0f;
	float costheta = sf::Random::Float() * 2.0f - 1.0f;
	float theta = glm::acos(costheta);
	unitVec.x = glm::sin(theta) * glm::cos(phi);
	unitVec.y = glm::sin(theta) * glm::sin(phi);
	unitVec.z = glm::cos(theta);
	return unitVec;
}

glm::quat sf::Random::Rotation()
{
	glm::quat rot;
	float u = Float();
	float v = Float();
	float w = Float();

	rot.w = glm::sqrt(1 - u) * glm::sin(2 * Math::Pi * v);
	rot.x = glm::sqrt(1 - u) * glm::cos(2 * Math::Pi * v);
	rot.y = glm::sqrt(u) * glm::sin(2 * Math::Pi * w);
	rot.z = glm::sqrt(u) * glm::cos(2 * Math::Pi * w);

	return rot;
}

glm::vec2 sf::Random::PointInCircle()
{
	float angle = Float() * 2.0f * glm::pi<float>();
	float radius = Float();
	float sep = glm::sqrt(radius);
	return glm::vec2(glm::cos(angle) * sep, glm::sin(angle) * sep);
}

glm::vec3 sf::Random::PointInSphere()
{
	glm::vec3 point = UnitVec3();
	float radius = Float();
	return point * glm::pow(radius, 1.0f / 3.0f);
}
