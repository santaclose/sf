layout(location = 0) out vec2 fScreenPos;

#include <assets/shaders/shared.h>

void main()
{
	gl_Position = GetCameraMatrix() * vec4(TransformPoint(GetModelTransform(), VA_Position), 1.0);
	fScreenPos = gl_Position.xy;
}