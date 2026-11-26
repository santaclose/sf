#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <unordered_map>
#include <string>

#include <Animation.h>
#include <Components/Transform.h>

namespace sf
{
	struct BoneData
	{
		const char* name = nullptr;
		int32_t parent = -1;
		Transform invModelTransform;
	};
	struct BlendSpacePoint1DCreateInfo
	{
		const char* animationName;
		float speed;
		float pos;
	};
	struct BlendSpacePoint2DCreateInfo
	{
		const char* animationName;
		float speed;
		glm::vec2 pos;
	};
	struct TwoBoneIkData
	{
		uint32_t elbowBone;
		const glm::vec3* targetPosEntitySpace;
		const glm::quat* targetRotEntitySpace;
		const float* armRotOffset;
	};

	struct SkeletonCoreData
	{
		std::vector<BoneData> boneData;
		std::vector<Transform> boneLocalTransforms;
		std::vector<Transform> boneTransforms;
		std::vector<Transform> skinningTransforms;

		void SolveTwoBoneIK(const TwoBoneIkData& ikData);
		void RotateLeafIK(const TwoBoneIkData& ikData);
		void PropagateLocalTransforms(const std::unordered_map<uint32_t, TwoBoneIkData>* ikMap = nullptr, bool computeSkinningTransforms = false);
	};

	struct SkeletonData
	{
		SkeletonCoreData core;
		std::vector<Animation::SkeletalAnimation> animations;
		std::unordered_map<std::string, uint32_t> animationMap;
		std::vector<Animation::Node> nodes;
		std::unordered_map<uint32_t, TwoBoneIkData> ikData;
		bool animate = false;

		uint32_t AddNodeSingle(const char* animationName, float speed = 1.0f);
		uint32_t AddNodeBlendSpace1D(const std::vector<BlendSpacePoint1DCreateInfo>& points, float pos, float* weightsQuery = nullptr);
		uint32_t AddNodeBlendSpace2D(const std::vector<BlendSpacePoint2DCreateInfo>& points, const glm::vec2& pos, float* weightsQuery = nullptr);
		inline void SetNodeWeight(uint32_t node, float weight) { nodes[node].single.weight = weight; }
		/* Removes every node and frees what they allocated */
		void ClearNodes();

		inline uint32_t GetBoneCount() const { return core.boneData.size(); }
		inline const BoneData& GetBoneData(uint32_t boneIndex) const { return core.boneData[boneIndex]; }
		inline const Transform& GetBoneTransform(uint32_t boneIndex) const { return core.boneTransforms[boneIndex]; }
		inline const Transform& GetBoneLocalTransform(uint32_t boneIndex) const { return core.boneLocalTransforms[boneIndex]; }
		inline const Transform& GetInverseModelTransform(uint32_t boneIndex) const { return core.boneData[boneIndex].invModelTransform; }
		inline const Transform* GetSkinningTransformBuffer() const { return core.skinningTransforms.data(); }
		inline const Transform* GetLocalTransformBuffer() const { return core.boneLocalTransforms.data(); }

		inline bool GetAnimate() { return animate; }
		inline void SetAnimate(bool value) { animate = value; }
		inline void SetBlendSpace1DPosition(uint32_t node, float pos) { assert(nodes[node].single.type == Animation::NodeType::BlendSpace1D); nodes[node].bs1d.pos = pos; }
		inline void SetBlendSpace2DPosition(uint32_t node, const glm::vec2& pos) { assert(nodes[node].single.type == Animation::NodeType::BlendSpace2D); nodes[node].bs2d.pos = pos; }

		void UpdateAnimation(float deltaTime);

		inline void AddTwoBoneIkData(uint32_t elbowBone, const glm::vec3* targetPosEntitySpace, const glm::quat* targetRotEntitySpace = nullptr, const float* armRotOffset = nullptr)
		{
			uint32_t shoulderBone = core.boneData[core.boneData[elbowBone].parent].parent;
			ikData[shoulderBone].targetPosEntitySpace = targetPosEntitySpace;
			ikData[shoulderBone].targetRotEntitySpace = targetRotEntitySpace;
			ikData[shoulderBone].armRotOffset = armRotOffset;
			ikData[shoulderBone].elbowBone = elbowBone;
		}
		void Destroy();
	};
}