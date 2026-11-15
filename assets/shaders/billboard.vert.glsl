layout(location = 4) out vec2 fTexCoords;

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

// Positions are already in world space, the renderer places the corners facing the camera
void main()
{
	fTexCoords = VA_UV;
	gl_Position = cameraMatrix * vec4(VA_Position, 1.0);
}
