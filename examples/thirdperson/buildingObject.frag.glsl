#include <assets/shaders/quaternion.h>

layout(location = 3) in vec3 fWorldPos;
layout(location = 5) in float fVertexAo;

uniform bool useSampler = true;
uniform sampler3D aoSampler;
uniform vec3 aoSamplerOrigin;
uniform vec3 aoSamplerSize;
uniform vec3 aoSamplerModelPosition;
uniform vec4 aoSamplerModelRotation;

void ImpostorBake()
{
	OUT_COLOR = vec4(vec3(pow(fVertexAo, 1.0 / 2.2)), 1.0);
}

void ImpostorDraw()
{
	if (useSampler)
	{
		vec4 rotUndo = QuatConjugate(aoSamplerModelRotation);
		vec3 vecModelSpace = QuatRotateVector(rotUndo, fWorldPos - aoSamplerModelPosition);
		vec3 sampleVector = (vecModelSpace - aoSamplerOrigin) / aoSamplerSize;
		OUT_COLOR.rgb *= pow(texture(aoSampler, sampleVector).r, 1.0 / 2.2);
	}
}

void main()
{
	ImpostorBake();
	ImpostorDraw();
}
