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

	struct AAB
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

	/* Smallest AABs containing each shape */
	inline AAB BoundingAAB(const Sphere& sphere)
	{
		return { sphere.center - sphere.radius, sphere.center + sphere.radius };
	}

	inline AAB BoundingAAB(const Capsule& capsule)
	{
		return { glm::min(capsule.centerA, capsule.centerB) - capsule.radius, glm::max(capsule.centerA, capsule.centerB) + capsule.radius };
	}

	inline AAB BoundingAAB(const Box& box)
	{
		/* Each world axis gets the box's half sizes projected on it */
		glm::mat3 rotation = glm::mat3_cast(box.orientation);
		glm::vec3 halfSize = box.size * 0.5f;
		glm::vec3 halfExtent =
			glm::abs(rotation[0]) * halfSize.x +
			glm::abs(rotation[1]) * halfSize.y +
			glm::abs(rotation[2]) * halfSize.z;
		return { box.center - halfExtent, box.center + halfExtent };
	}
}