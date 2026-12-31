#include <assets/shaders/quaternion.h>
#include <assets/shaders/shared.h>

layout(location = 3) in vec3 fWorldPos;
// layout(location = 5) in float fVertexAo;

uniform sampler3D aoSampler;
/* Same bounds as aoSampler, 1 inside the walls */
uniform sampler3D solidSampler;
uniform vec3 aoSamplerOrigin;
uniform vec3 aoSamplerSize;
uniform vec3 aoSamplerModelPosition;
uniform vec4 aoSamplerModelRotation;

float Solid(vec3 modelPoint)
{
	return texture(solidSampler, (modelPoint - aoSamplerOrigin) / aoSamplerSize).r;
}

void main()
{
	/* Sampled one voxel in front of the surface. Walls are thinner than a voxel, so on the surface the filtering would
	also blend in the AO from the other side of the wall */
	vec3 normal = normalize(cross(dFdx(fWorldPos), dFdy(fWorldPos)));
	if (dot(normal, GetCameraPosition() - fWorldPos) < 0.0)
		normal = -normal;
	float voxelSize = aoSamplerSize.x / float(textureSize(aoSampler, 0).x);
	vec3 samplePoint = fWorldPos + normal * voxelSize;

	vec4 rotUndo = QuatConjugate(aoSamplerModelRotation);
	vec3 vecModelSpace = QuatRotateVector(rotUndo, samplePoint - aoSamplerModelPosition);

	/* Near a corner the sample is also next to other walls, so it moves away from the ones on each side of it */
	vec3 modelNormal = QuatRotateVector(rotUndo, normal);
	vec3 tangent = normalize(abs(modelNormal.y) > 0.9 ? vec3(1.0, 0.0, 0.0) : cross(vec3(0.0, 1.0, 0.0), modelNormal));
	vec3 bitangent = cross(modelNormal, tangent);
	float solidDistance = voxelSize * 0.5;
	/* One direction at a time, the second one from the moved position. Right under a ceiling the reads to the sides would hit
	the ceiling too, look solid on both sides and cancel out */
	vecModelSpace += bitangent * (Solid(vecModelSpace - bitangent * solidDistance) - Solid(vecModelSpace + bitangent * solidDistance)) * voxelSize;
	vecModelSpace += tangent * (Solid(vecModelSpace - tangent * solidDistance) - Solid(vecModelSpace + tangent * solidDistance)) * voxelSize;
	vec3 sampleVector = (vecModelSpace - aoSamplerOrigin) / aoSamplerSize;

	float raw = texture(aoSampler, sampleVector).r;
	OUT_COLOR = vec4(vec3(pow(raw, 1.0 / 2.2)), 1.0);
}