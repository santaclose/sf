#pragma once

#include <Components/Transform.h>
#include <glm/glm.hpp>

namespace sf
{
	struct Sphere
	{
		glm::vec3 center = glm::vec3(0.0f, 0.0f, 0.0f);
		float radius = 0.5f;
		inline Sphere ApplyTransform(const Transform& transform) const
		{
			Sphere out;
			out.radius = this->radius * transform.scale;
			out.center = transform.ApplyToPoint(this->center);
			return out;
		}
	};

	struct Capsule
	{
		glm::vec3 centerA = glm::vec3(0.0f, -0.5f, 0.0f);
		glm::vec3 centerB = glm::vec3(0.0f, 0.5f, 0.0f);
		float radius = 0.5f;
		inline Capsule ApplyTransform(const Transform& transform) const
		{
			Capsule out;
			out.radius = this->radius * transform.scale;
			out.centerA = transform.ApplyToPoint(this->centerA);
			out.centerB = transform.ApplyToPoint(this->centerB);
			return out;
		}
	};

	struct Box
	{
		glm::vec3 size = glm::vec3(1.0f, 1.0f, 1.0f);
		glm::vec3 center = glm::vec3(0.0f, 0.0f, 0.0f);
		glm::quat orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		inline Box ApplyTransform(const Transform& transform) const
		{
			Box out;
			out.size = this->size * transform.scale;
			out.orientation = transform.rotation * this->orientation;
			out.center = transform.ApplyToPoint(this->center);
			return out;
		}
	};

	struct AABB
	{
		glm::vec3 min = glm::vec3(-0.5f, -0.5f, -0.5f);
		glm::vec3 max = glm::vec3(0.5f, 0.5f, 0.5f);
		inline Box ApplyTransform(const Transform& transform) const
		{
			Box box;
			box.center = (min + max) / 2.0f;
			box.size = max - min;
			return box.ApplyTransform(transform);
		}
	};
}