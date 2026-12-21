layout(location = 0) out vec3 fColor;

#include <assets/shaders/shared.h>

void main()
{
	fColor = VA_Color;
	gl_Position = GetCameraMatrix() * vec4(VA_Position, 1.0);
}