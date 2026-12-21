#include <assets/shaders/quaternion.h>
#ifndef TRANSFORM_H
#define TRANSFORM_H

/* Same as sf::Transform, uniform scale */
struct Transform
{
	vec3 position;
	vec4 rotation;
	float scale;
};

vec3 TransformPoint(Transform t, vec3 p)
{
	return QuatRotateVector(t.rotation, p * t.scale) + t.position;
}
#endif
