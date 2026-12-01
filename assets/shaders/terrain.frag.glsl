in TE_OUT {
	vec3 worldPos;
	vec2 uv;
} fs_in;

uniform sampler2D aoTexture;

void main()
{
	OUT_COLOR = vec4(vec3(texture(aoTexture, fs_in.uv).r), 1.0);
}