#include <assets/shaders/quaternion.h>

layout(location = 0) out mat3 fTBN;
layout(location = 3) out vec3 fWorldPos;
layout(location = 4) out vec2 fTexCoords;
layout(location = 5) out float fVertexAo;

layout(binding = 0) uniform SharedGpuData
{
	mat4 modelMatrix;
	mat4 cameraMatrix;
	float cameraPositionX;
	float cameraPositionY;
	float cameraPositionZ;
	float renderTargetSizeX;
	float renderTargetSizeY;
};

layout (binding = 1) buffer SkinningTransformsBuffer
{
	vec4 skinningTransforms[];
};

struct Transform
{
	vec3 position;
	vec4 rotation;
	float scale;
};

Transform ReadSkinningTransform(float boneIndex)
{
	vec4 a = skinningTransforms[int(boneIndex) * 2];
	vec4 b = skinningTransforms[int(boneIndex) * 2 + 1];
	return Transform(a.xyz, vec4(a.w, b.xyz), b.w);
}

#if HAS_VA_BoneIndices && HAS_VA_BoneWeights
uniform bool animate = false;
#endif

void main()
{
#if HAS_VA_UV
	fTexCoords = VA_UV;
#endif

#if HAS_VA_AO
	fVertexAo = VA_AO;
#endif

	vec3 position = VA_Position;
	vec4 rotation = QUATERNION_IDENTITY;
#if HAS_VA_BoneIndices && HAS_VA_BoneWeights
	if (animate)
	{
		/* Use dual quaternion skinning */
		vec4 real = vec4(0.0);
		vec4 dual = vec4(0.0);
		float scale = 0.0;
		vec4 firstRotation = ReadSkinningTransform(VA_BoneIndices.x).rotation;
		for (int i = 0; i < 4; i++)
		{
			Transform bone = ReadSkinningTransform(VA_BoneIndices[i]);
			// q and -q are the same rotation, flip to the side of the first bone so they don't cancel out when added
			vec4 boneRotation = dot(firstRotation, bone.rotation) < 0.0 ? -bone.rotation : bone.rotation;
			real += VA_BoneWeights[i] * boneRotation;
			dual += VA_BoneWeights[i] * 0.5 * QuatMultiply(vec4(bone.position, 0.0), boneRotation);
			scale += VA_BoneWeights[i] * bone.scale;
		}
		float realLength = length(real);
		rotation = real / realLength;
		dual /= realLength;
		vec3 translation = 2.0 * QuatMultiply(dual, QuatConjugate(rotation)).xyz;
		position = QuatRotateVector(rotation, VA_Position * scale) + translation;
	}
#endif

#if HAS_VA_Normal
	vec3 N = normalize(vec3(modelMatrix * vec4(QuatRotateVector(rotation, VA_Normal), 0.0)));
#if HAS_VA_Tangent
	vec3 T = normalize(vec3(modelMatrix * vec4(QuatRotateVector(rotation, VA_Tangent), 0.0)));
	vec3 B = normalize(vec3(modelMatrix * vec4(QuatRotateVector(rotation, cross(VA_Normal, VA_Tangent)), 0.0)));
#else
	vec3 helper = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
	vec3 T = normalize(cross(helper, N));
	vec3 B = cross(N, T);
#endif
	fTBN = mat3(T, B, N);
#endif

	fWorldPos = (modelMatrix * vec4(position, 1.0)).rgb;
	gl_Position = cameraMatrix * modelMatrix * vec4(position, 1.0);
}
