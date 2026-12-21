out VS_OUT {
	vec3 pos;
	vec2 uv;
} vs_out;

#include <assets/shaders/shared.h>

void main()
{
	vs_out.pos = TransformPoint(GetModelTransform(), VA_Position);
	vs_out.uv = VA_UV;
}