layout(location = 0) out vec4 fColor;

#include <assets/shaders/shared.h>

float random(vec2 st) {
	return fract(sin(dot(st.xy,
		vec2(12.9898, 78.233))) *
		43758.5453123);
}

void main()
{
	gl_Position = GetCameraMatrix() * vec4(TransformPoint(GetModelTransform(), VA_Position), 1.0f);
	fColor = vec4(random(vec2(VA_Position.x, VA_Position.y)), random(vec2(VA_Position.y, VA_Position.x)), random(vec2(VA_Position.x * 2.0, VA_Position.y)), 1.0);
}