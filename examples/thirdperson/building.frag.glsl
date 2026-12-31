#include <assets/shaders/quaternion.h>
#include <assets/shaders/shared.h>

layout(location = 3) in vec3 fWorldPos;
// layout(location = 5) in float fVertexAo;

uniform sampler3D aoSampler;
uniform vec3 aoSamplerOrigin;
uniform vec3 aoSamplerSize;
uniform vec3 aoSamplerModelPosition;
uniform vec4 aoSamplerModelRotation;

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
	vec3 sampleVector = (vecModelSpace - aoSamplerOrigin) / aoSamplerSize;

	float raw = texture(aoSampler, sampleVector).r;
	OUT_COLOR = vec4(vec3(pow(raw, 1.0 / 2.2)), 1.0);
}