layout(location = 4) out vec2 fTexCoords;

#include <assets/shaders/shared.h>

// Positions are already in world space, the renderer places the corners facing the camera
void main()
{
	fTexCoords = VA_UV;
	gl_Position = GetCameraMatrix() * vec4(VA_Position, 1.0);
}
