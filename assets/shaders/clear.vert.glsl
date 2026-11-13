void main()
{
	/* At the far plane so it can be written with the depth test always passing */
	gl_Position = vec4(VA_Position.xy, 1.0, 1.0);
}