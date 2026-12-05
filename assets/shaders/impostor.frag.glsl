/* See impostor.vert */
layout(location = 0) in vec3 fFrameHit0;
layout(location = 1) in vec3 fFrameHit1;
layout(location = 2) in vec3 fFrameHit2;
layout(location = 3) in vec3 fFrameParallax0;
layout(location = 4) in vec3 fFrameParallax1;
layout(location = 5) in vec3 fFrameParallax2;
layout(location = 6) in vec4 fFrameCorners01;
layout(location = 7) in vec3 fFrameCorner2AndSize;
layout(location = 8) in vec3 fFrameWeights;

uniform sampler2D albedoAtlas;
/* Depth in a, 0.5 on the frame's plane through the bounding sphere's center, 0 and 1 at the front and back of the sphere */
uniform sampler2D normalDepthAtlas;
/* Impostor::alphaCutoff */
uniform float alphaCutoff;

vec4 SampleFrame(vec3 frameHit, vec3 frameParallax, vec2 frameCorner)
{
	float frameSize = fFrameCorner2AndSize.z;
	vec2 planeUv = frameHit.xy / frameHit.z + 0.5;
	/* The mip level comes from the position on the plane, the shifted one jumps at depth edges */
	vec2 gradientX = dFdx(planeUv) * frameSize;
	vec2 gradientY = dFdy(planeUv) * frameSize;
	/* Moves along the view ray to the surface the frame's own camera saw there, so the three frames show the same point.
	The bake gives depth to the empty texels too, from the closest surface, so it moves smoothly past the silhouette */
	float depth = textureGrad(normalDepthAtlas, frameCorner + clamp(planeUv, 0.002, 0.998) * frameSize, gradientX, gradientY).a;
	vec2 frameUv = planeUv + frameParallax.xy / max(frameParallax.z, 1e-4) * (0.5 - depth);
	/* Clamped so filtering doesn't reach into the neighbouring frame */
	vec4 color = textureGrad(albedoAtlas, frameCorner + clamp(frameUv, 0.002, 0.998) * frameSize, gradientX, gradientY);
	/* Outside the frame is a neighbouring frame */
	bool insideFrame = all(greaterThanEqual(frameUv, vec2(0.0))) && all(lessThanEqual(frameUv, vec2(1.0)));
	return insideFrame ? color : vec4(0.0);
}

void main()
{
	/* The bake resolved its samples over transparent black, so colors are already multiplied by their coverage and blend as is */
	vec4 color = fFrameWeights.x * SampleFrame(fFrameHit0, fFrameParallax0, fFrameCorners01.xy) +
		fFrameWeights.y * SampleFrame(fFrameHit1, fFrameParallax1, fFrameCorners01.zw) +
		fFrameWeights.z * SampleFrame(fFrameHit2, fFrameParallax2, fFrameCorner2AndSize.xy);
	vec3 albedo = min(color.rgb / max(color.a, 1.0 / 255.0), vec3(1.0));
	/* Sharpened for alpha to coverage like tree.frag, around the cutoff */
	float width = max(fwidth(color.a), 0.0001);
	float alpha = clamp((color.a - alphaCutoff) / width + 0.5, 0.0, 1.0);
	OUT_COLOR = vec4(albedo, alpha);
}
