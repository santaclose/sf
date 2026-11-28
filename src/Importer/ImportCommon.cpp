#include "ImportCommon.h"

#include <cassert>
#include <set>
#include <algorithm>
#include <unordered_set>
#include <unordered_map>
#include <glm/glm.hpp>
#include <meshoptimizer.h>

void sf::ImportCommon::OptimizeMesh(Buffer::Layout vertexLayout, uint8_t*& vertexBuffer, uint32_t& vertexCount, std::vector<uint32_t>& indices, std::vector<uint32_t>& pieces)
{
	if (vertexBuffer == nullptr || vertexCount == 0 || indices.size() == 0)
		return;
	assert(indices.size() % 3 == 0);
	const Buffer::ComponentInfo* positionInfo = vertexLayout.GetComponentInfo(Buffer::Component::Position);
	assert(positionInfo != nullptr && positionInfo->dataType == DataType::vec3f32);
	size_t vertexSize = vertexLayout.GetSize();

	/* Indexing, vertices are merged when all their bytes match, so the vertex buffer should be zero initialized */
	{
		std::vector<uint32_t> remap(vertexCount);
		size_t uniqueVertexCount = meshopt_generateVertexRemap(remap.data(), indices.data(), indices.size(), vertexBuffer, vertexCount, vertexSize);
		meshopt_remapIndexBuffer(indices.data(), indices.data(), indices.size(), remap.data());
		uint8_t* indexedVertexBuffer = new uint8_t[uniqueVertexCount * vertexSize];
		meshopt_remapVertexBuffer(indexedVertexBuffer, vertexBuffer, vertexCount, vertexSize, remap.data());
		delete[] vertexBuffer;
		vertexBuffer = indexedVertexBuffer;
		vertexCount = (uint32_t) uniqueVertexCount;
	}

	/* Each piece is a range of the index buffer, the first one always starts at 0 */
	std::vector<uint32_t> rangeStarts = pieces;
	if (rangeStarts.size() == 0 || rangeStarts[0] != 0)
		rangeStarts.insert(rangeStarts.begin(), 0);
	auto GetRangeEnd = [&](uint32_t i, size_t indexCount) { return i + 1 < rangeStarts.size() ? rangeStarts[i + 1] : (uint32_t) indexCount; };

	/* Vertex cache optimization */
	for (uint32_t i = 0; i < rangeStarts.size(); i++)
	{
		uint32_t start = rangeStarts[i];
		uint32_t end = GetRangeEnd(i, indices.size());
		meshopt_optimizeVertexCache(indices.data() + start, indices.data() + start, end - start, vertexCount);
	}

	/* Vertex fetch optimization, it also drops vertices no triangle uses */
	{
		uint8_t* fetchOptimizedVertexBuffer = new uint8_t[vertexCount * vertexSize];
		vertexCount = (uint32_t) meshopt_optimizeVertexFetch(fetchOptimizedVertexBuffer, indices.data(), indices.size(), vertexBuffer, vertexCount, vertexSize);
		delete[] vertexBuffer;
		vertexBuffer = fetchOptimizedVertexBuffer;
	}

	/* Index filtering, removes degenerate and duplicate triangles by comparing positions */
	{
		std::vector<uint32_t> unfilteredIndices = indices;
		std::vector<uint32_t> filteredRangeStarts(rangeStarts.size());
		uint32_t filteredIndexCount = 0;
		for (uint32_t i = 0; i < rangeStarts.size(); i++)
		{
			uint32_t start = rangeStarts[i];
			uint32_t end = GetRangeEnd(i, unfilteredIndices.size());
			filteredRangeStarts[i] = filteredIndexCount;
			filteredIndexCount += (uint32_t) meshopt_filterIndexBuffer(indices.data() + filteredIndexCount, unfilteredIndices.data() + start, end - start,
				vertexBuffer + positionInfo->byteOffset, vertexCount, sizeof(glm::vec3), vertexSize);
		}
		indices.resize(filteredIndexCount);

		/* Ranges keep their order, so each piece moves to where its range starts now */
		for (uint32_t& pieceStart : pieces)
			for (uint32_t i = 0; i < rangeStarts.size(); i++)
				if (rangeStarts[i] == pieceStart)
				{
					pieceStart = filteredRangeStarts[i];
					break;
				}
	}
}

void sf::ImportCommon::RemoveUnusedBones(MeshData& mesh, SkeletonData& skeleton)
{
	/* Mesh must have bone indices */
	assert(mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);

	/* Find bones used by the mesh, slots with zero weight don't count */
	bool meshHasBoneWeights = mesh.vertexBufferLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr;
	std::unordered_set<uint32_t> bonesUsedByMesh;
	for (uint32_t i = 0; i < mesh.vertexCount; i++)
	{
		const glm::u16vec4* boneIndicesPointer = mesh.ReadVertexComponent<glm::u16vec4>(Buffer::Component::BoneIndices, i);
		const glm::vec4* boneWeightsPointer = meshHasBoneWeights ? mesh.ReadVertexComponent<glm::vec4>(Buffer::Component::BoneWeights, i) : nullptr;
		for (uint32_t j = 0; j < 4; j++)
			if (boneWeightsPointer == nullptr || (*boneWeightsPointer)[j] > 0.0f)
				bonesUsedByMesh.insert((*boneIndicesPointer)[j]);
	}

	/* Count the children leading to used bones, bones come after their parents */
	uint32_t totalBoneCount = (uint32_t)skeleton.GetBoneCount();
	std::vector<bool> subtreeHasUsedBone(totalBoneCount, false);
	std::vector<uint32_t> usedBranchCount(totalBoneCount, 0);
	for (int32_t i = totalBoneCount - 1; i >= 0; i--)
	{
		if (bonesUsedByMesh.find(i) != bonesUsedByMesh.end())
			subtreeHasUsedBone[i] = true;
		int32_t parent = skeleton.GetBoneData(i).parent;
		if (parent != -1 && subtreeHasUsedBone[i])
		{
			subtreeHasUsedBone[parent] = true;
			usedBranchCount[parent]++;
		}
	}

	/* Unused bones at the top are merged into their only child leading to used bones, until reaching a used bone or one with
	more than one such child, which is kept so the skeleton keeps a single root */
	std::unordered_set<uint32_t> keptBones = bonesUsedByMesh;
	for (uint32_t i = 0; i < totalBoneCount; i++)
	{
		if (skeleton.GetBoneData(i).parent != -1 || !subtreeHasUsedBone[i])
			continue;
		uint32_t currentBone = i;
		while (bonesUsedByMesh.find(currentBone) == bonesUsedByMesh.end() && usedBranchCount[currentBone] == 1)
		{
			for (uint32_t child = currentBone + 1; child < totalBoneCount; child++)
				if (skeleton.GetBoneData(child).parent == (int32_t)currentBone && subtreeHasUsedBone[child])
				{
					currentBone = child;
					break;
				}
		}
		keptBones.insert(currentBone);
	}

	/* Other unused bones between a kept bone and its closest kept ancestor are merged into it, from the top one down. An unused
	bone with more than one child leading to used bones is merged into each of them */
	std::unordered_map<uint32_t, std::vector<uint32_t>> mergedChainPerBone;
	std::unordered_map<uint32_t, int32_t> usedParentPerBone;
	std::unordered_set<uint32_t> mergedBones;
	for (uint32_t i = 0; i < totalBoneCount; i++)
	{
		if (keptBones.find(i) == keptBones.end())
			continue;
		std::vector<uint32_t>& chain = mergedChainPerBone[i];
		int32_t currentParent = skeleton.GetBoneData(i).parent;
		while (currentParent != -1 && keptBones.find(currentParent) == keptBones.end())
		{
			chain.insert(chain.begin(), currentParent);
			mergedBones.insert(currentParent);
			currentParent = skeleton.GetBoneData(currentParent).parent;
		}
		usedParentPerBone[i] = currentParent;
	}

	/* Compute bone remapping, kept bones keep their order so parents stay before their children */
	std::unordered_map<uint32_t, uint32_t> depthPerBone;
	std::unordered_map<uint32_t, uint32_t> boneRemapping;
	uint32_t newBoneIndex = 0;
#ifdef SF_DEBUG
	printf("[ImportCommon] Remove unused bones draft:\n");
#endif
	for (uint32_t i = 0; i < totalBoneCount; i++)
	{
#ifdef SF_DEBUG
		int32_t currentParent = skeleton.GetBoneData(i).parent;
		if (currentParent == -1)
			depthPerBone[i] = 0;
		else
			depthPerBone[i] = depthPerBone[currentParent] + 1;
		for (uint32_t j = 0; j < depthPerBone[i] + 1; j++)
			printf("   ");
#endif
		if (keptBones.find(i) != keptBones.end())
		{
#ifdef SF_DEBUG
			if (bonesUsedByMesh.find(i) != bonesUsedByMesh.end())
				printf("used bone (%u -> %u)\n", i, newBoneIndex);
			else
				printf("unused, but KEPT bone with %u used branches (%u -> %u)\n", usedBranchCount[i], i, newBoneIndex);
#endif
			boneRemapping[i] = newBoneIndex;
			newBoneIndex++;
		}
#ifdef SF_DEBUG
		else if (mergedBones.find(i) != mergedBones.end())
			printf("MERGED bone (%u)\n", i);
		else
			printf("UNUSED bone (%u)\n", i);
#endif
	}

	uint32_t keptBoneCount = newBoneIndex;
	assert(totalBoneCount >= keptBoneCount);
	if (totalBoneCount == keptBoneCount)
	{
		printf("[ImportCommon] All %u bones are in use, skipping\n", totalBoneCount);
		return;
	}
	printf("[ImportCommon] Keeping %u of %u bones (%u used by the mesh), removing %u (%u merged into their children)\n", keptBoneCount, totalBoneCount, (uint32_t)bonesUsedByMesh.size(), totalBoneCount - keptBoneCount, (uint32_t)mergedBones.size());

	/* Bake merged bone animations into the kept bones below them */
	for (Animation::SkeletalAnimation& sa : skeleton.animations)
	{
		std::unordered_set<uint32_t> animatedBones;
		for (const Animation::Channel& ch : sa.channels)
			animatedBones.insert(ch.bone);

		std::vector<Animation::Channel> newChannels;
		std::unordered_set<uint32_t> bakedBones;
		for (const auto& [bone, chain] : mergedChainPerBone)
		{
			if (chain.size() == 0)
				continue;
			bool needsBaking = animatedBones.find(bone) != animatedBones.end();
			for (uint32_t mergedBone : chain)
				needsBaking = needsBaking || animatedBones.find(mergedBone) != animatedBones.end();
			if (!needsBaking)
				continue;
			bakedBones.insert(bone);

			/* Sample at every key time of the bone and the bones merged into it */
			std::set<float> times;
			for (const Animation::Channel& ch : sa.channels)
				if (ch.bone == bone || std::find(chain.begin(), chain.end(), ch.bone) != chain.end())
					times.insert(sa.samplers[ch.samplerIndex].inputs.begin(), sa.samplers[ch.samplerIndex].inputs.end());

			Animation::Sampler translation, rotation, scale;
			translation.interpolation = rotation.interpolation = scale.interpolation = Animation::Sampler::InterpolationType::LINEAR;
			std::vector<Transform> pose = skeleton.core.boneLocalTransforms;
			for (float time : times)
			{
				Animation::SampleToBones(sa, pose.data(), time);
				Transform combined = pose[chain[0]];
				for (uint32_t j = 1; j < chain.size(); j++)
					combined.Apply(pose[chain[j]]);
				combined.Apply(pose[bone]);

				translation.inputs.push_back(time);
				rotation.inputs.push_back(time);
				scale.inputs.push_back(time);
				translation.outputsVec4.push_back(glm::vec4(combined.position, 0.0f));
				rotation.outputsVec4.push_back(glm::vec4(combined.rotation.x, combined.rotation.y, combined.rotation.z, combined.rotation.w));
				scale.outputsVec4.push_back(glm::vec4(combined.scale, combined.scale, combined.scale, combined.scale));
			}

			Animation::Sampler* newSamplers[3] = { &translation, &rotation, &scale };
			Animation::Channel::PathType paths[3] = { Animation::Channel::PathType::TRANSLATION, Animation::Channel::PathType::ROTATION, Animation::Channel::PathType::SCALE };
			for (uint32_t j = 0; j < 3; j++)
			{
				newChannels.push_back({ paths[j], bone, (uint32_t)sa.samplers.size() });
				sa.samplers.push_back(*newSamplers[j]);
			}
		}

		/* Keep channels of kept bones that were not baked, then add the baked ones */
		std::erase_if(sa.channels, [&](const Animation::Channel& ch) {
			return keptBones.find(ch.bone) == keptBones.end() || bakedBones.find(ch.bone) != bakedBones.end(); });
		sa.channels.insert(sa.channels.end(), newChannels.begin(), newChannels.end());
		for (Animation::Channel& ch : sa.channels)
			ch.bone = boneRemapping[ch.bone];
	}

	/* Update skeleton, a bone's local transform now includes the bones merged into it */
	std::vector<Transform> newBoneLocalTransforms(keptBoneCount);
	std::vector<Transform> newBoneTransforms(keptBoneCount);
	std::vector<BoneData> newBoneData(keptBoneCount);
	for (const auto& [bone, chain] : mergedChainPerBone)
	{
		uint32_t targetBone = boneRemapping[bone];
		Transform localTransform = chain.size() > 0 ? skeleton.GetBoneLocalTransform(chain[0]) : skeleton.GetBoneLocalTransform(bone);
		if (chain.size() > 0)
		{
			for (uint32_t j = 1; j < chain.size(); j++)
				localTransform.Apply(skeleton.GetBoneLocalTransform(chain[j]));
			localTransform.Apply(skeleton.GetBoneLocalTransform(bone));
		}
		newBoneLocalTransforms[targetBone] = localTransform;
		newBoneTransforms[targetBone] = skeleton.GetBoneTransform(bone);
		newBoneData[targetBone] = skeleton.GetBoneData(bone);
		newBoneData[targetBone].parent = usedParentPerBone[bone] == -1 ? -1 : boneRemapping[usedParentPerBone[bone]];
	}
	skeleton.core.skinningTransforms.resize(keptBoneCount);
	for (Animation::Node& an : skeleton.nodes)
		an.single.boneCount = keptBoneCount;

	std::unordered_map<uint32_t, TwoBoneIkData> newIkData;
	for (const auto& [shoulderBone, data] : skeleton.ikData)
	{
		if (boneRemapping.find(shoulderBone) == boneRemapping.end() || boneRemapping.find(data.elbowBone) == boneRemapping.end())
		{
			printf("[ImportCommon] Removing two bone ik data of bone %u, one of its bones was removed\n", data.elbowBone);
			continue;
		}
		newIkData[boneRemapping[shoulderBone]] = data;
		newIkData[boneRemapping[shoulderBone]].elbowBone = boneRemapping[data.elbowBone];
	}
	skeleton.core.boneLocalTransforms = newBoneLocalTransforms;
	skeleton.core.boneTransforms = newBoneTransforms;
	skeleton.core.boneData = newBoneData;
	skeleton.ikData = newIkData;

	/* Update mesh, zero weight slots of removed bones point at bone 0 */
	for (uint32_t i = 0; i < mesh.vertexCount; i++)
	{
		glm::u16vec4* boneIndicesPointer = mesh.AccessVertexComponent<glm::u16vec4>(Buffer::Component::BoneIndices, i);
		for (uint32_t j = 0; j < 4; j++)
		{
			auto remapped = boneRemapping.find((*boneIndicesPointer)[j]);
			(*boneIndicesPointer)[j] = remapped == boneRemapping.end() ? 0 : (uint16_t) remapped->second;
		}
	}
}
