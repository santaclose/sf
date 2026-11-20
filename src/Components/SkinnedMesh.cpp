#include "SkinnedMesh.h"

void sf::ApplySkeleton(const Transform* skinningTransformBuffer, const MeshData& inputMesh, MeshData& outputMesh)
{
	assert(inputMesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);
	assert(inputMesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr);
	assert(outputMesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::Position) != nullptr);

	for (uint32_t i = 0; i < inputMesh.vertexCount; i++)
	{
		const glm::vec4* indices = inputMesh.ReadVertexComponent<glm::vec4>(Buffer::Component::BoneIndices, i);
		const glm::vec4* weights = inputMesh.ReadVertexComponent<glm::vec4>(Buffer::Component::BoneWeights, i);

		/* Use dual quaternion skinning */
		glm::quat real(0.0f, 0.0f, 0.0f, 0.0f);
		glm::quat dual(0.0f, 0.0f, 0.0f, 0.0f);
		float scale = 0.0f;
		const glm::quat& firstRotation = skinningTransformBuffer[(uint32_t) indices->x].rotation;
		for (uint32_t b = 0; b < 4; b++)
		{
			const Transform& bone = skinningTransformBuffer[(uint32_t) (*indices)[b]];
			// q and -q are the same rotation, flip to the side of the first bone so they don't cancel out when added
			glm::quat boneRotation = glm::dot(firstRotation, bone.rotation) < 0.0f ? -bone.rotation : bone.rotation;
			real += (*weights)[b] * boneRotation;
			dual += (*weights)[b] * 0.5f * (glm::quat(0.0f, bone.position) * boneRotation);
			scale += (*weights)[b] * bone.scale;
		}
		float realLength = glm::length(real);
		Transform blended;
		blended.rotation = real / realLength;
		glm::quat translation = 2.0f * (dual / realLength) * glm::conjugate(blended.rotation);
		blended.position = glm::vec3(translation.x, translation.y, translation.z);
		blended.scale = scale;

		const glm::vec3* inPos = inputMesh.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, i);
		glm::vec3* outPos = outputMesh.AccessVertexComponent<glm::vec3>(Buffer::Component::Position, i);

		*outPos = blended.ApplyToPoint(*inPos);
	}
}

void sf::SkinnedMesh::ComputeBoundingGeometry()
{
	assert(skeletonData != nullptr);
	const MeshData* sourceMeshData = GetSourceMeshData();
	static const Buffer::Layout positionOnlyVertexLayout = Buffer::Layout({
		Buffer::Component::Position
	});
	MeshData tempM;
	tempM.vertexBufferLayout = positionOnlyVertexLayout;
	tempM.vertexCount = sourceMeshData->vertexCount;
	tempM.vertexBuffer = new uint8_t[sizeof(glm::vec3) * sourceMeshData->vertexCount];
	SkeletonCoreData tempS = skeletonData->core;
	const std::vector<Animation::SkeletalAnimation>& animations = skeletonData->animations;

	/* Get keyframes */
	std::vector<std::unordered_set<float>> allKeyFrameTimesPerAnimation(animations.size());
	for (uint32_t i = 0; i < animations.size(); i++)
	{
		const Animation::SkeletalAnimation& anim = animations[i];
		for (const Animation::Channel& channel : anim.channels)
		{
			const Animation::Sampler& sampler = anim.samplers[channel.samplerIndex];
			if (sampler.inputs.size() > sampler.outputsVec4.size())
				continue;

			for (float samplerInput : sampler.inputs)
				allKeyFrameTimesPerAnimation[i].insert(samplerInput);
		}
	}

	/* Bounding box containing every animation */
	boundingAAB.min = glm::vec3(std::numeric_limits<float>::max());
	boundingAAB.max = glm::vec3(-std::numeric_limits<float>::max());
	for (uint32_t i = 0; i < animations.size(); i++)
	{
		const Animation::SkeletalAnimation& anim = animations[i];
		for (float kf : allKeyFrameTimesPerAnimation[i])
		{
			Animation::SampleToBones(anim, tempS.boneLocalTransforms.data(), kf);
			tempS.PropagateLocalTransforms(nullptr, true);

			ApplySkeleton(tempS.skinningTransforms.data(), *sourceMeshData, tempM);
			for (uint32_t vi = 0; vi < tempM.vertexCount; vi++)
			{
				const glm::vec3* vertexPos = tempM.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, vi);
				boundingAAB.min = glm::min(boundingAAB.min, *vertexPos);
				boundingAAB.max = glm::max(boundingAAB.max, *vertexPos);
			}
		}
	}

	/* Bounding sphere containing every animation */
	boundingSphere.center = (boundingAAB.min + boundingAAB.max) * 0.5f;
	float maxDistanceSq = 0.0f;
	for (uint32_t i = 0; i < animations.size(); i++)
	{
		const Animation::SkeletalAnimation& anim = animations[i];
		for (float kf : allKeyFrameTimesPerAnimation[i])
		{
			Animation::SampleToBones(anim, tempS.boneLocalTransforms.data(), kf);
			tempS.PropagateLocalTransforms(nullptr, true);

			ApplySkeleton(tempS.skinningTransforms.data(), *sourceMeshData, tempM);
			for (uint32_t vi = 0; vi < tempM.vertexCount; vi++)
			{
				const glm::vec3* vertexPos = tempM.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, vi);
				float distSq = glm::distance2(boundingSphere.center, *vertexPos);
				if (distSq > maxDistanceSq)
					maxDistanceSq = distSq;
			}
		}
	}
	boundingSphere.radius = glm::sqrt(maxDistanceSq);
	tempM.Destroy();
}