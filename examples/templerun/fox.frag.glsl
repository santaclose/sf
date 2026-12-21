layout(location = 3) in vec3 fWorldPos;
layout(location = 5) in float fVertexAo;

#include <assets/shaders/shared.h>

uniform vec3 color = vec3(1.0, 1.0, 1.0);
// Same as the clear color in templerun.cpp
const vec3 fogColor = vec3(0.62, 0.78, 0.92);

// The fox has no normals, it is shaded with its baked vertex ambient occlusion like thirdperson's generic.frag
void main()
{
	vec3 litColor = color * pow(fVertexAo, 1.0 / 2.2);
	float fog = 1.0 - exp(-length(fWorldPos - GetCameraPosition()) * 0.018);
	OUT_COLOR = vec4(mix(litColor, fogColor, fog), 1.0);
}
