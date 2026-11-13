#version 450

// Vulkan GLSL used by the NVRHI renderer to draw text and BezierImages with slughorn

layout(location = 0) in vec2 inPosition; // render target pixels, y going down
layout(location = 1) in vec2 inEmCoord;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec4 inBandTransform; // bandScaleX/Y, bandOffsetX/Y
layout(location = 4) in vec4 inShapeData; // bandTexX/Y, bandMaxX/Y
layout(location = 5) in vec4 inGradientX; // xyz: em space to gradient space x, w: gradient texture row
layout(location = 6) in vec4 inGradientY; // xyz: em space to gradient space y, w: 0 color, 1 linear, 2 radial
layout(location = 7) in float inStrokeRadius; // > 0: the curves are the center line of a stroke

layout(push_constant) uniform PushConstants
{
	vec2 renderTargetSize;
	float gradientCount;
};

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
	gl_Position = vec4(inPosition.x / renderTargetSize.x * 2.0 - 1.0, -inPosition.y / renderTargetSize.y * 2.0 + 1.0, 0.0, 1.0);
}
