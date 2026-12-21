layout(location = 4) out vec2 fTexCoords;

#include <assets/shaders/shared.h>

uniform float voxelSize;
uniform uint bufferSelect;

void main()
{
	fTexCoords = VA_UV;
	vec3 voxelPos = bufferSelect != 0 ? VOXELS_BIG_LOAD_POSITION : VOXELS_SMALL_LOAD_POSITION;
	gl_Position = GetCameraMatrix() * vec4(TransformPoint(GetModelTransform(), voxelPos + VA_Position * voxelSize), 1.0);
}