layout(location = 0) in mat3 fTBN;

void main()
{
	/* The back of a double sided face points the other way */
	vec3 normal = normalize(fTBN[2]) * (gl_FrontFacing ? 1.0 : -1.0);
	/* The orthographic bake camera spans the bounding sphere, so depth goes linearly from its front (0) to its back (1) */
	OUT_COLOR = vec4(normal * 0.5 + 0.5, gl_FragCoord.z);
}
