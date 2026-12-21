#include <assets/shaders/transform.h>
#ifndef SHARED_H
#define SHARED_H

/* Same layout as sf::Renderer::SharedGpuData, set by the renderer for each draw. Read it with the getters below */
layout(std140, binding = 0) uniform SharedGpuData
{
	float modelPositionX;
	float modelPositionY;
	float modelPositionZ;
	float modelRotationX;
	float modelRotationY;
	float modelRotationZ;
	float modelRotationW;
	float modelScale;
	mat4 cameraMatrix;
	float cameraPositionX;
	float cameraPositionY;
	float cameraPositionZ;
	float renderTargetSizeX;
	float renderTargetSizeY;
};

Transform GetModelTransform()
{
	return Transform(vec3(modelPositionX, modelPositionY, modelPositionZ), vec4(modelRotationX, modelRotationY, modelRotationZ, modelRotationW), modelScale);
}

mat4 GetCameraMatrix()
{
	return cameraMatrix;
}

vec3 GetCameraPosition()
{
	return vec3(cameraPositionX, cameraPositionY, cameraPositionZ);
}

vec2 GetRenderTargetSize()
{
	return vec2(renderTargetSizeX, renderTargetSizeY);
}

/* From pixels with y going down to clip space */
vec4 PixelSpaceToGlSpace(vec2 pixel)
{
	return vec4(pixel.x / renderTargetSizeX * 2.0 - 1.0, -pixel.y / renderTargetSizeY * 2.0 + 1.0, 0.0, 1.0);
}
#endif
