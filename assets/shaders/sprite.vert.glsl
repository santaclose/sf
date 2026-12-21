layout(location = 4) out vec2 fTexCoords;

#include <assets/shaders/shared.h>

void main()
{
	fTexCoords = VA_UV;
	gl_Position = PixelSpaceToGlSpace(VA_Position.xy);
}