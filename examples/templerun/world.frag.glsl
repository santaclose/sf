layout(location = 0) in mat3 fTBN;
layout(location = 3) in vec3 fWorldPos;

#include <assets/shaders/shared.h>

layout(binding = 0) uniform SharedGpuData
{
	mat4 modelMatrix;
	mat4 cameraMatrix;
	float cameraPositionX;
	float cameraPositionY;
	float cameraPositionZ;
	float renderTargetSizeX;
	float renderTargetSizeY;
};

uniform vec3 color = vec3(1.0, 1.0, 1.0);
// Same as the clear color in templerun.cpp
const vec3 fogColor = vec3(0.62, 0.78, 0.92);

// One sun and an ambient term, fading into the sky color with distance
void main()
{
	vec3 normal = normalize(fTBN[2]);
	vec3 sunDirection = normalize(vec3(0.4, 1.0, 0.25));
	float diffuse = max(dot(normal, sunDirection), 0.0);
	float sky = normal.y * 0.5 + 0.5;
	vec3 litColor = color * (0.25 + 0.15 * sky + 0.7 * diffuse);
	float fog = 1.0 - exp(-length(fWorldPos - CAMERA_POSITION_VEC) * 0.018);
	OUT_COLOR = vec4(mix(litColor, fogColor, fog), 1.0);
}
