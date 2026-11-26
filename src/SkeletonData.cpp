#include "SkeletonData.h"

#include <cstring>
#include <glm/gtx/vector_angle.hpp>

void sf::SkeletonCoreData::RotateLeafIK(const TwoBoneIkData& ikData)
{
	uint32_t elbowBoneId = ikData.elbowBone;
	const BoneData* elbowBone = &(boneData[elbowBoneId]);
	uint32_t armBoneId = elbowBone->parent;
	boneLocalTransforms[elbowBoneId].rotation = glm::inverse(boneTransforms[armBoneId].rotation) * *ikData.targetRotEntitySpace;
}

void sf::SkeletonCoreData::SolveTwoBoneIK(const TwoBoneIkData& ikData)
{
	uint32_t elbowBoneId = ikData.elbowBone;
	const BoneData* elbowBone = &(boneData[elbowBoneId]);
	uint32_t armBoneId = elbowBone->parent;
	const BoneData* armBone = &(boneData[armBoneId]);
	uint32_t shoulderBoneId = armBone->parent;
	const BoneData* shoulderBone = &(boneData[shoulderBoneId]);
	uint32_t shoulderParentBoneId = shoulderBone->parent;

	assert(shoulderParentBoneId != ~0);
	Transform temp = boneTransforms[shoulderParentBoneId];
	temp.Apply(boneLocalTransforms[shoulderBoneId]);
	glm::vec3 a = temp.position;
	glm::quat a_gr = temp.rotation;
	temp.Apply(boneLocalTransforms[armBoneId]);
	glm::vec3 b = temp.position;
	glm::quat b_gr = temp.rotation;
	temp.Apply(boneLocalTransforms[elbowBoneId]);
	glm::vec3 c = temp.position;

	assert(ikData.targetPosEntitySpace != nullptr);
	glm::vec3 t = *ikData.targetPosEntitySpace;
	glm::quat& a_lr = boneLocalTransforms[shoulderBoneId].rotation;
	glm::quat& b_lr = boneLocalTransforms[armBoneId].rotation;

	float eps = 0.01f;
	float lab = glm::length(b - a);
	float lcb = glm::length(b - c);
	float lat = glm::clamp(glm::length(t - a), eps, lab + lcb - eps);

	float ac_ab_0 = glm::acos(glm::clamp(glm::dot(
		glm::normalize(c - a),
		glm::normalize(b - a)), -1.0f, 1.0f));

	float ba_bc_0 = glm::acos(glm::clamp(glm::dot(
		glm::normalize(a - b),
		glm::normalize(c - b)), -1.0f, 1.0f));

	float ac_at_0 = glm::acos(glm::clamp(glm::dot(
		glm::normalize(c - a),
		glm::normalize(t - a)), -1.0f, 1.0f));

	float ac_ab_1 = glm::acos(glm::clamp((lcb * lcb - lab * lab - lat * lat) / (-2.0f * lab * lat), -1.0f, 1.0f));
	float ba_bc_1 = glm::acos(glm::clamp((lat * lat - lab * lab - lcb * lcb) / (-2.0f * lab * lcb), -1.0f, 1.0f));

	glm::vec3 axis0 = glm::normalize(glm::cross(c - a, b - a));

	glm::vec3 axis1 = glm::normalize(glm::cross(c - a, t - a));

	glm::quat r0 = glm::angleAxis(ac_ab_1 - ac_ab_0, glm::inverse(a_gr) * axis0);
	glm::quat r1 = glm::angleAxis(ba_bc_1 - ba_bc_0, glm::inverse(b_gr) * axis0);
	glm::quat r2 = glm::angleAxis(ac_at_0, glm::inverse(a_gr) * axis1);

	glm::quat rotOffset = ikData.armRotOffset != nullptr ?
		glm::angleAxis(*ikData.armRotOffset, glm::inverse(a_gr) * glm::normalize(t - a)) :
		glm::identity<glm::quat>();

	a_lr = a_lr * (rotOffset * r2 * r0);
	b_lr = b_lr * r1;
}

void sf::SkeletonCoreData::PropagateLocalTransforms(const std::unordered_map<uint32_t, TwoBoneIkData>* ikMap, bool computeSkinningTransforms)
{
	const TwoBoneIkData* nextIkLeafToRotateData = nullptr;
	for (uint32_t i = 0; i < boneData.size(); i++)
	{
		if (ikMap != nullptr)
		{
			if (ikMap->find(i) != ikMap->end())
			{
				SolveTwoBoneIK(ikMap->at(i));
				nextIkLeafToRotateData = &ikMap->at(i);
			}
			else if (nextIkLeafToRotateData != nullptr &&
				i == nextIkLeafToRotateData->elbowBone &&
				nextIkLeafToRotateData->targetRotEntitySpace != nullptr)
			{
				RotateLeafIK(*nextIkLeafToRotateData);
				nextIkLeafToRotateData = nullptr;
			}
		}

		const BoneData* currentBone = &(boneData[i]);
		if (currentBone->parent < 0)
			boneTransforms[i] = boneLocalTransforms[i];
		else
		{
			boneTransforms[i] = boneTransforms[currentBone->parent];
			boneTransforms[i].Apply(boneLocalTransforms[i]);
		}
		if (computeSkinningTransforms)
		{
			skinningTransforms[i] = boneTransforms[i];
			skinningTransforms[i].Apply(currentBone->invModelTransform);
		}
	}
}

uint32_t sf::SkeletonData::AddNodeSingle(const char* animationName, float speed)
{
	uint32_t boneCount = GetBoneCount();
	nodes.emplace_back();
	nodes.back().single.type = Animation::NodeType::Single;
	if (nodes.size() == 1)
		nodes.back().single.weight = 1.0f;
	nodes.back().single.timer = 0.0f;
	nodes.back().single.animation = &animations[animationMap[animationName]];
	nodes.back().single.speed = speed;
	nodes.back().single.pose = new Transform[boneCount];
	/* We need to memcpy because not all data comes from animation samplers */
	memcpy(nodes.back().single.pose, GetLocalTransformBuffer(), boneCount * sizeof(Transform));
	nodes.back().single.boneCount = boneCount;
	return nodes.size() - 1;
}

uint32_t sf::SkeletonData::AddNodeBlendSpace1D(const std::vector<BlendSpacePoint1DCreateInfo>& points, float pos, float* weightsQuery)
{
	uint32_t boneCount = GetBoneCount();
	nodes.emplace_back();
	nodes.back().bs1d.type = Animation::NodeType::BlendSpace1D;
	if (nodes.size() == 1)
		nodes.back().bs1d.weight = 1.0f;
	nodes.back().bs1d.timer = 0.0f;
	nodes.back().bs1d.duration = -1.0f;
	nodes.back().bs1d.prevFrameDuration = -1.0f;
	Animation::BlendSpacePoint1D* blendSpacePoints = new Animation::BlendSpacePoint1D[points.size()];
	nodes.back().bs1d.pointCount = points.size();
	for (int i = 0; i < points.size(); i++)
	{
		blendSpacePoints[i].animation = &animations[animationMap[points[i].animationName]];
		blendSpacePoints[i].pos = points[i].pos;
		blendSpacePoints[i].speed = points[i].speed;
		blendSpacePoints[i].pose = new Transform[boneCount];
		/* We need to memcpy because not all data comes from animation samplers */
		memcpy(blendSpacePoints[i].pose, GetLocalTransformBuffer(), boneCount * sizeof(Transform));
	}
	nodes.back().bs1d.points = blendSpacePoints;
	nodes.back().bs1d.pos = pos;
	nodes.back().bs1d.pose = new Transform[boneCount];
	nodes.back().bs1d.boneCount = boneCount;
	nodes.back().bs1d.weightsQuery = weightsQuery;
	return nodes.size() - 1;
}

uint32_t sf::SkeletonData::AddNodeBlendSpace2D(const std::vector<BlendSpacePoint2DCreateInfo>& points, const glm::vec2& pos, float* weightsQuery)
{
	uint32_t boneCount = GetBoneCount();
	nodes.emplace_back();
	nodes.back().bs2d.type = Animation::NodeType::BlendSpace2D;
	if (nodes.size() == 1)
		nodes.back().bs2d.weight = 1.0f;
	nodes.back().bs2d.timer = 0.0f;
	nodes.back().bs2d.duration = -1.0f;
	nodes.back().bs2d.prevFrameDuration = -1.0f;
	Animation::BlendSpacePoint2D* blendSpacePoints = new Animation::BlendSpacePoint2D[points.size()];
	nodes.back().bs2d.pointCount = points.size();
	for (int i = 0; i < points.size(); i++)
	{
		blendSpacePoints[i].animation = &animations[animationMap[points[i].animationName]];
		blendSpacePoints[i].pos = points[i].pos;
		blendSpacePoints[i].speed = points[i].speed;
		blendSpacePoints[i].pose = new Transform[boneCount];
		/* We need to memcpy because not all data comes from animation samplers */
		memcpy(blendSpacePoints[i].pose, GetLocalTransformBuffer(), boneCount * sizeof(Transform));
	}
	nodes.back().bs2d.points = blendSpacePoints;
	nodes.back().bs2d.pos = pos;
	nodes.back().bs2d.pose = new Transform[boneCount];
	nodes.back().bs2d.boneCount = boneCount;
	float* blendMatrix = new float[points.size() * points.size()];
	Math::ComputePointWeightBlendMatrix2D(&blendSpacePoints[0].pos, points.size(), blendMatrix, sizeof(Animation::BlendSpacePoint2D));
	nodes.back().bs2d.blendMatrix = blendMatrix;
	nodes.back().bs2d.weightsQuery = weightsQuery;
	return nodes.size() - 1;
}

void sf::SkeletonData::UpdateAnimation(float deltaTime)
{
	uint32_t nodeCount = nodes.size();
	if (nodeCount == 0)
		return;

	// Update nodes
	for (int i = 0; i < nodeCount; i++)
		Animation::AdvanceNode(nodes[i], deltaTime);

	// Node blending
	float* weights = (float*)alloca(sizeof(float) * nodeCount);
	for (int j = 0; j < nodeCount; j++)
		weights[j] = nodes[j].single.weight;

	for (int i = 0; i < GetBoneCount(); i++)
	{
		if (nodeCount < 2)
		{
			core.boneLocalTransforms[i].position = nodes[0].single.pose[i].position;
			core.boneLocalTransforms[i].rotation = nodes[0].single.pose[i].rotation;
			core.boneLocalTransforms[i].scale = nodes[0].single.pose[i].scale;
		}
		else
		{
			glm::vec3* inpos = (glm::vec3*)alloca(sizeof(glm::vec3) * nodeCount);
			glm::quat* inrot = (glm::quat*)alloca(sizeof(glm::quat) * nodeCount);
			float* inscale = (float*)alloca(sizeof(float) * nodeCount);
			for (int j = 0; j < nodeCount; j++)
			{
				inpos[j] = nodes[j].single.pose[i].position;
				inrot[j] = nodes[j].single.pose[i].rotation;
				inscale[j] = nodes[j].single.pose[i].scale;
			}
			Math::WeightedBlend(inpos, weights, nodeCount, core.boneLocalTransforms[i].position);
			Math::WeightedBlend(inrot, weights, nodeCount, core.boneLocalTransforms[i].rotation);
			Math::WeightedBlend(inscale, weights, nodeCount, core.boneLocalTransforms[i].scale);
		}
	}

	core.PropagateLocalTransforms(&ikData, true);
}

void sf::SkeletonData::ClearNodes()
{
	for (Animation::Node& node : nodes)
	{
		switch (node.single.type)
		{
		case Animation::NodeType::Single:
			delete[] node.single.pose;
			break;
		case Animation::NodeType::BlendSpace1D:
			for (uint32_t i = 0; i < node.bs1d.pointCount; i++)
				delete[] node.bs1d.points[i].pose;
			delete[] node.bs1d.points;
			delete[] node.bs1d.pose;
			break;
		case Animation::NodeType::BlendSpace2D:
			for (uint32_t i = 0; i < node.bs2d.pointCount; i++)
				delete[] node.bs2d.points[i].pose;
			delete[] node.bs2d.points;
			delete[] node.bs2d.pose;
			delete[] node.bs2d.blendMatrix;
			break;
		}
	}
	nodes.clear();
}

void sf::SkeletonData::Destroy()
{
	*this = SkeletonData();
}