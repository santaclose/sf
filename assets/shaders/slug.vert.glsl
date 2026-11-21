#version 450

// Draws text, VectorImages and VectorBillboards with slughorn, used as is by both renderers,
// VULKAN is only defined when glslang compiles it for the NVRHI renderer

layout(location = 0) in vec3 inPosition; // render target pixels with y going down, or world space for billboards
layout(location = 1) in vec2 inEmCoord;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec4 inBandTransform; // bandScaleX/Y, bandOffsetX/Y
layout(location = 4) in vec4 inShapeData; // bandTexX/Y, bandMaxX/Y
layout(location = 5) in vec4 inGradientX; // xyz: em space to gradient space x, w: gradient texture row
layout(location = 6) in vec4 inGradientY; // xyz: em space to gradient space y, w: 0 color, 1 linear, 2 radial
layout(location = 7) in float inStrokeRadius; // > 0: the curves are the center line of a stroke

#ifdef VULKAN
layout(push_constant) uniform PushConstants
{
	mat4 positionToClip;
	float gradientCount;
};
#else
uniform mat4 positionToClip;
#endif

layout(location = 0) out vec2 fEmCoord;
layout(location = 1) out vec4 fColor;
layout(location = 2) flat out vec4 fBandTransform;
layout(location = 3) flat out vec4 fShapeData;
layout(location = 4) flat out vec4 fGradientX;
layout(location = 5) flat out vec4 fGradientY;
layout(location = 6) flat out float fStrokeRadius;

void main()
{
	fEmCoord = inEmCoord;
	fColor = inColor;
	fBandTransform = inBandTransform;
	fShapeData = inShapeData;
	fGradientX = inGradientX;
	fGradientY = inGradientY;
	fStrokeRadius = inStrokeRadius;
	gl_Position = positionToClip * vec4(inPosition, 1.0);
}
