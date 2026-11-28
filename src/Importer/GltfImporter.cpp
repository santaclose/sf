#include "GltfImporter.h"

#include <fstream>
#include <algorithm>
#include <iostream>
#include <tiny_gltf.h>
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <FileUtils.h>
#include <Animation.h>
#include <Importer/ImportCommon.h>

namespace sf::GltfImporter
{
	std::vector<tinygltf::Model*> models;

	bool GenerateMeshDataInternal(int id, Buffer::Layout vertexLayout, MeshData& meshData, const std::unordered_map<uint32_t, uint32_t>* nodeToBone, const tinygltf::Skin* skin);
	bool GenerateSkeleton(int id, SkeletonData& skeleton, int index, std::unordered_map<uint32_t, uint32_t>& nodeToBone);
}

int sf::GltfImporter::Load(const std::string& filePath)
{
	static std::unordered_map <std::string, int> alreadyImportedCache;
	if (alreadyImportedCache.find(filePath) != alreadyImportedCache.end())
		return alreadyImportedCache[filePath];

	std::string ext = std::string(FileUtils::ExtensionFromPath(filePath));
	bool isGlb = ext == "glb";
	bool isGltf = ext == "gltf";
	if (!isGlb && !isGltf)
	{
		printf("[GltfImporter] Invalid file extension %s\n", ext.c_str());
		return -1;
	}

	tinygltf::Model* newModel = new tinygltf::Model();

	tinygltf::TinyGLTF loader;
	std::string err;
	std::string warn;

	bool ret;
	if (isGlb)
	{
		printf("[GltfImporter] Loading GLB: %s\n", filePath.c_str());
		ret = loader.LoadBinaryFromFile(newModel, &err, &warn, filePath);
	}
	else
	{
		printf("[GltfImporter] Loading GLTF: %s\n", filePath.c_str());
		ret = loader.LoadASCIIFromFile(newModel, &err, &warn, filePath);
	}

	if (!warn.empty())
		printf("[GltfImporter] Warn: %s\n", warn.c_str());

	if (!err.empty())
		printf("[GltfImporter] Err: %s\n", err.c_str());

	if (!ret)
	{
		printf("[GltfImporter] Failed to parse glTF\n");
		delete newModel;
		return -1;
	}

	int newId = models.size();
	alreadyImportedCache[filePath] = newId;

	printf("[GltfImporter] Assigning ID %u to file %s\n", newId, filePath.c_str());
	models.push_back(newModel);
	return newId;
}

void sf::GltfImporter::Destroy(int id)
{
	assert(id > -1 && id < models.size());
	assert(models[id] != nullptr);
	delete models[id];
	models[id] = nullptr;
}

/* Shared by GenerateMeshData and GenerateSkinnedMeshData, vertex bone indices are only written when nodeToBone and skin are given */
// https://github.com/SaschaWillems/Vulkan/blob/master/examples/gltfloading/gltfloading.cpp
bool sf::GltfImporter::GenerateMeshDataInternal(int id, Buffer::Layout vertexLayout, MeshData& meshData, const std::unordered_map<uint32_t, uint32_t>* nodeToBone, const tinygltf::Skin* skin)
{
	tinygltf::Model& model = *(models[id]);

	// assert(mesh.pieces == nullptr && mesh.vertexBuffer == nullptr && mesh.indexBuffer == nullptr);
	bool meshHasNormals = vertexLayout.GetComponentInfo(Buffer::Component::Normal) != nullptr;
	bool meshHasUVs = vertexLayout.GetComponentInfo(Buffer::Component::UV) != nullptr;
	bool meshHasBoneIndices = vertexLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr;
	bool meshHasBoneWeights = vertexLayout.GetComponentInfo(Buffer::Component::BoneWeights) != nullptr;

	DataType positionDataType = vertexLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	assert(positionDataType == DataType::vec3f32);

	if (meshHasNormals)
	{
		DataType normalDataType = vertexLayout.GetComponentInfo(Buffer::Component::Normal)->dataType;
		assert(normalDataType == DataType::vec3f32);
	}
	if (meshHasUVs)
	{
		DataType uvsDataType = vertexLayout.GetComponentInfo(Buffer::Component::UV)->dataType;
		assert(uvsDataType == DataType::vec2f32);
	}

	uint8_t* vertexBuffer = nullptr;
	uint32_t vertexCount = 0;
	std::vector<uint32_t> indices;
	std::vector<uint32_t> pieces;

	for (const tinygltf::Mesh& gltfMesh : model.meshes)
	{
		for (auto& prim : gltfMesh.primitives)
		{
			uint32_t vertexStart = static_cast<uint32_t>(vertexCount);
			uint32_t indexCount = 0;

			size_t primitiveVertexCount = 0;
			// Vertices
			{
				const float* positionBuffer = nullptr;
				const float* normalsBuffer = nullptr;
				const float* texCoordsBuffer = nullptr;
				const float* boneWeightsBuffer = nullptr;
				const void* jointsBuffer = nullptr;

				if (prim.attributes.find("POSITION") != prim.attributes.end())
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.attributes.find("POSITION")->second];
					const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
					positionBuffer = reinterpret_cast<const float*>(&(model.buffers[view.buffer].data[accessor.byteOffset + view.byteOffset]));
					primitiveVertexCount = accessor.count;
				}
				if (prim.attributes.find("NORMAL") != prim.attributes.end())
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.attributes.find("NORMAL")->second];
					const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
					normalsBuffer = reinterpret_cast<const float*>(&(model.buffers[view.buffer].data[accessor.byteOffset + view.byteOffset]));
				}
				if (prim.attributes.find("TEXCOORD_0") != prim.attributes.end())
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.attributes.find("TEXCOORD_0")->second];
					const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
					texCoordsBuffer = reinterpret_cast<const float*>(&(model.buffers[view.buffer].data[accessor.byteOffset + view.byteOffset]));
				}
				if (prim.attributes.find("WEIGHTS_0") != prim.attributes.end())
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.attributes.find("WEIGHTS_0")->second];
					const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
					boneWeightsBuffer = reinterpret_cast<const float*>(&(model.buffers[view.buffer].data[accessor.byteOffset + view.byteOffset]));
				}
				int jointComponentType;
				if (prim.attributes.find("JOINTS_0") != prim.attributes.end())
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.attributes.find("JOINTS_0")->second];
					const tinygltf::BufferView& view = model.bufferViews[accessor.bufferView];
					jointComponentType = accessor.componentType;
					jointsBuffer = &(model.buffers[view.buffer].data[accessor.byteOffset + view.byteOffset]);
				}

				uint8_t* oldVertexBuffer = vertexBuffer;
				vertexCount += primitiveVertexCount;
				/* Initialize vertex buffer with zeroes for components we don't write */
				vertexBuffer = new uint8_t[vertexLayout.GetSize() * vertexCount]();
				if (oldVertexBuffer != nullptr)
				{
					memcpy(vertexBuffer, oldVertexBuffer, vertexLayout.GetSize() * vertexStart);
					delete[] oldVertexBuffer;
				}

				// Create Vertices
				for (uint32_t i = 0; i < primitiveVertexCount; i++)
				{
					glm::vec3* posPtr = vertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Position, vertexStart + i);
					*posPtr = { positionBuffer[i * 3 + 0], positionBuffer[i * 3 + 1], positionBuffer[i * 3 + 2] };
					if (normalsBuffer && meshHasNormals)
					{
						glm::vec3* normalPtr = vertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Normal, vertexStart + i);
						*normalPtr = glm::normalize(glm::vec3(normalsBuffer[i * 3 + 0], normalsBuffer[i * 3 + 1], normalsBuffer[i * 3 + 2]));
					}
					if (texCoordsBuffer && meshHasUVs)
					{
						glm::vec2* uvsPtr = vertexLayout.Access<glm::vec2>(vertexBuffer, Buffer::Component::UV, vertexStart + i);
						*uvsPtr = { texCoordsBuffer[i * 2 + 0], 1.0 - texCoordsBuffer[i * 2 + 1] };
					}
					if (jointsBuffer && meshHasBoneIndices)
					{
						assert(vertexLayout.GetComponentInfo(Buffer::Component::BoneIndices)->dataType == DataType::vec4u16);
						assert(nodeToBone != nullptr && skin != nullptr); // need mapping from gltf node to bone index to set vertex bone indices
						if (jointComponentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
						{
							const uint8_t* buf = static_cast<const uint8_t*>(jointsBuffer);
							glm::u16vec4* boneIndicesPtr = vertexLayout.Access<glm::u16vec4>(vertexBuffer, Buffer::Component::BoneIndices, vertexStart + i);
							*boneIndicesPtr = {
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 0]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 1]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 2]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 3]]) };
						}
						else // unsigned short
						{
							const uint16_t* buf = static_cast<const uint16_t*>(jointsBuffer);
							glm::u16vec4* boneIndicesPtr = vertexLayout.Access<glm::u16vec4>(vertexBuffer, Buffer::Component::BoneIndices, vertexStart + i);
							*boneIndicesPtr = {
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 0]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 1]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 2]]),
								(uint16_t)nodeToBone->at(skin->joints[buf[i * 4 + 3]]) };
						}
					}
					if (boneWeightsBuffer && meshHasBoneWeights)
					{
						glm::vec4* boneWeightsPtr = vertexLayout.Access<glm::vec4>(vertexBuffer, Buffer::Component::BoneWeights, vertexStart + i);
						*boneWeightsPtr = { boneWeightsBuffer[i * 4 + 0], boneWeightsBuffer[i * 4 + 1], boneWeightsBuffer[i * 4 + 2], boneWeightsBuffer[i * 4 + 3] };
					}
				}
			}
			// Indices
			{
				if (prim.indices < 0)
				{
					uint32_t startIndex = indices.size();
					pieces.push_back(startIndex);
					indices.resize(startIndex + primitiveVertexCount);
					for (uint32_t i = startIndex; i < indices.size(); i++)
						indices[i] = vertexStart + (i - startIndex);
				}
				else
				{
					const tinygltf::Accessor& accessor = model.accessors[prim.indices];
					const tinygltf::BufferView& bufferView = model.bufferViews[accessor.bufferView];
					const tinygltf::Buffer& buffer = model.buffers[bufferView.buffer];

					indexCount += static_cast<uint32_t>(accessor.count);

					// glTF supports different component types of indices
					switch (accessor.componentType)
					{
					case TINYGLTF_PARAMETER_TYPE_UNSIGNED_INT:
					{
						uint32_t* buf = new uint32_t[accessor.count];
						memcpy(buf, &buffer.data[accessor.byteOffset + bufferView.byteOffset], accessor.count * sizeof(uint32_t));
						pieces.push_back(indices.size());
						for (size_t index = 0; index < accessor.count; index++)
							indices.push_back(buf[index] + vertexStart);
						delete[] buf;
						break;
					}
					case TINYGLTF_PARAMETER_TYPE_UNSIGNED_SHORT:
					{
						uint16_t* buf = new uint16_t[accessor.count];
						memcpy(buf, &buffer.data[accessor.byteOffset + bufferView.byteOffset], accessor.count * sizeof(uint16_t));
						pieces.push_back(indices.size());
						for (size_t index = 0; index < accessor.count; index++)
							indices.push_back(buf[index] + vertexStart);
						delete[] buf;
						break;
					}
					case TINYGLTF_PARAMETER_TYPE_UNSIGNED_BYTE:
					{
						uint8_t* buf = new uint8_t[accessor.count];
						memcpy(buf, &buffer.data[accessor.byteOffset + bufferView.byteOffset], accessor.count * sizeof(uint8_t));
						pieces.push_back(indices.size());
						for (size_t index = 0; index < accessor.count; index++)
							indices.push_back(buf[index] + vertexStart);
						delete[] buf;
						break;
					}
					default:
						std::cerr << "[GltfImporter] Index component type " << accessor.componentType << " not supported!" << std::endl;
						return false;
					}
				}
			}
		}
	}

	ImportCommon::OptimizeMesh(vertexLayout, vertexBuffer, vertexCount, indices, pieces);
	meshData.Destroy();
	meshData.Create(vertexLayout, vertexBuffer, vertexCount, indices, &pieces);
	printf("[GltfImporter] Generated mesh data with %u vertices, %u indices, and %u pieces for ID %u\n", meshData.vertexCount, meshData.indexCount, meshData.pieceCount, id);
	return true;
}

bool sf::GltfImporter::GenerateMeshData(int id, Buffer::Layout vertexLayout, MeshData& meshData)
{
	assert(id > -1 && id < models.size());
	assert(models[id] != nullptr);
	assert(vertexLayout.GetComponentInfo(Buffer::Component::BoneIndices) == nullptr); // skinned meshes are imported with GenerateSkinnedMeshData

	return GenerateMeshDataInternal(id, vertexLayout, meshData, nullptr, nullptr);
}

bool sf::GltfImporter::GenerateBitmap(int id, int index, Bitmap& bitmap)
{
	assert(id > -1 && id < models.size());
	assert(models[id] != nullptr);

	tinygltf::Model& model = *models[id];

	if (model.textures.size() <= index)
		return false;

	tinygltf::Image& image = model.images[model.textures[index].source];

	DataType dataType;
	switch (image.pixel_type)
	{
	case TINYGLTF_COMPONENT_TYPE_BYTE:
		dataType = DataType::i8;
		break;
	case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
		dataType = DataType::u8;
		break;
	case TINYGLTF_COMPONENT_TYPE_SHORT:
		dataType = DataType::i16;
		break;
	case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
		dataType = DataType::u16;
		break;
	case TINYGLTF_COMPONENT_TYPE_INT:
		dataType = DataType::i32;
		break;
	case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
		dataType = DataType::u32;
		break;
	case TINYGLTF_COMPONENT_TYPE_FLOAT:
		dataType = DataType::f32;
		break;
	case TINYGLTF_COMPONENT_TYPE_DOUBLE:
		dataType = DataType::f64;
		break;
	}

	bitmap.Destroy();
	bitmap.dataType = dataType;
	bitmap.channelCount = image.component;
	bitmap.width = image.width;
	bitmap.height = image.height;

	uint32_t dataTypeSize = GetDataTypeSize(dataType);
	bitmap.buffer = new uint8_t[dataTypeSize * (bitmap.width) * (bitmap.height) * (bitmap.channelCount)];
	memcpy(bitmap.buffer, &image.image.at(0), dataTypeSize * bitmap.width * bitmap.height * bitmap.channelCount);
	return true;
}

namespace sf::GltfImporter
{
	void GenerateSkeletonProcessNodes(const tinygltf::Model& model, int node, SkeletonCoreData& skeletonCore, std::unordered_map<uint32_t, uint32_t>& nodeToBone, int parentBone = -1)
	{
		if (node < 0)
		{
			/* No skeleton root given, start from every node without a parent, other nodes are reached through them */
			std::vector<bool> isChild(model.nodes.size(), false);
			for (const tinygltf::Node& n : model.nodes)
				for (int child : n.children)
					isChild[child] = true;
			for (int node = 0; node < model.nodes.size(); node++)
				if (!isChild[node])
					GenerateSkeletonProcessNodes(model, node, skeletonCore, nodeToBone, parentBone);
			return;
		}

		skeletonCore.boneData.emplace_back();
		skeletonCore.boneLocalTransforms.emplace_back();
		BoneData& currentBone = skeletonCore.boneData.back();
		Transform& currentBoneTransform = skeletonCore.boneLocalTransforms.back();

		if (model.nodes[node].scale.size() == 3)
			currentBoneTransform.SetScale(glm::vec3(model.nodes[node].scale[0], model.nodes[node].scale[1], model.nodes[node].scale[2]));
		if (model.nodes[node].translation.size() == 3)
			currentBoneTransform.position = glm::make_vec3(model.nodes[node].translation.data());
		if (model.nodes[node].rotation.size() == 4)
			currentBoneTransform.rotation = glm::make_quat(model.nodes[node].rotation.data());
		if (model.nodes[node].matrix.size() == 16)
		{
			assert(model.nodes[node].scale.size() != 3);
			assert(model.nodes[node].translation.size() != 3);
			assert(model.nodes[node].rotation.size() != 4);
			glm::mat4 tempmat = glm::make_mat4x4(model.nodes[node].matrix.data());
			currentBoneTransform = Transform::FromMatrix(tempmat);
		}

		int currentBoneIndex = skeletonCore.boneData.size() - 1;
		nodeToBone[node] = currentBoneIndex;
		currentBone.parent = parentBone;

		for (int child : model.nodes[node].children)
			GenerateSkeletonProcessNodes(model, child, skeletonCore, nodeToBone, currentBoneIndex);
	}
}

bool sf::GltfImporter::GenerateSkeleton(int id, SkeletonData& skeleton, int index, std::unordered_map<uint32_t, uint32_t>& nodeToBone)
{
	assert(id > -1 && id < models.size());
	assert(models[id] != nullptr);

	tinygltf::Model& model = *models[id];

	if (model.skins.size() <= index)
		return false;

	skeleton.Destroy();
	SkeletonCoreData& skeletonCore = skeleton.core;

	/* Generate skeleton */
	int rootBoneNode = model.skins[index].skeleton;
	nodeToBone.clear();
	GenerateSkeletonProcessNodes(model, rootBoneNode, skeletonCore, nodeToBone);

	/* Skeleton must have a single root */
	assert(std::count_if(skeletonCore.boneData.begin(), skeletonCore.boneData.end(), [](const BoneData& bd) { return bd.parent == -1; }) == 1);
	skeletonCore.boneTransforms.resize(skeletonCore.boneLocalTransforms.size());

	/* Copy inverse model matrix for each bone */
	std::vector<glm::mat4> invModelMatricesTemp;
	const tinygltf::Accessor& accessor = model.accessors[model.skins[index].inverseBindMatrices];
	const tinygltf::BufferView& bufferView = model.bufferViews[accessor.bufferView];
	const tinygltf::Buffer& buffer = model.buffers[bufferView.buffer];
	invModelMatricesTemp.resize(accessor.count);
	memcpy(invModelMatricesTemp.data(), &buffer.data[accessor.byteOffset + bufferView.byteOffset], accessor.count * sizeof(glm::mat4));
	for (size_t i = 0; i < model.skins[index].joints.size(); i++)
	{
		BoneData& targetBoneData = skeletonCore.boneData[nodeToBone[model.skins[index].joints[i]]];
		targetBoneData.invModelTransform = Transform::FromMatrix(invModelMatricesTemp[i]);
		targetBoneData.name = model.nodes[model.skins[index].joints[i]].name.c_str();
	}

	std::cout << "[GltfImporter] Generated skeleton with " << skeletonCore.boneData.size() << " bones\n";
	assert(skeletonCore.boneData.size() <= 65536); // vertex bone indices are u16

	/* Reserve space for skinning transforms */
	skeletonCore.skinningTransforms.resize(skeletonCore.boneData.size());

	/* Load animations */
	for (tinygltf::Animation& anim : model.animations)
	{
		skeleton.animations.emplace_back();
		Animation::SkeletalAnimation& skeletonAnimation = skeleton.animations.back();
		skeletonAnimation.name = anim.name.c_str();
		skeleton.animationMap[skeletonAnimation.name] = (uint32_t) (skeleton.animations.size() - 1);
		std::cout << "[GltfImporter] Importing animation " << skeletonAnimation.name << std::endl;
		for (auto& samp : anim.samplers)
		{
			skeletonAnimation.samplers.emplace_back();
			Animation::Sampler& sampler = skeletonAnimation.samplers.back();

			if (samp.interpolation == "LINEAR")
				sampler.interpolation = Animation::Sampler::InterpolationType::LINEAR;
			if (samp.interpolation == "STEP")
				sampler.interpolation = Animation::Sampler::InterpolationType::STEP;
			if (samp.interpolation == "CUBICSPLINE")
				sampler.interpolation = Animation::Sampler::InterpolationType::CUBICSPLINE;

			// Read sampler input time values
			{
				const tinygltf::Accessor& accessor = model.accessors[samp.input];
				const tinygltf::BufferView& bufferView = model.bufferViews[accessor.bufferView];
				const tinygltf::Buffer& buffer = model.buffers[bufferView.buffer];

				assert(accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT);

				const void* dataPtr = &buffer.data[accessor.byteOffset + bufferView.byteOffset];
				const float* buf = static_cast<const float*>(dataPtr);
				for (size_t index = 0; index < accessor.count; index++)
					sampler.inputs.push_back(buf[index]);

				for (auto input : sampler.inputs)
				{
					if (input < skeletonAnimation.start)
						skeletonAnimation.start = input;
					if (input > skeletonAnimation.end)
						skeletonAnimation.end = input;
				}
			}

			// Read sampler output T/R/S values 
			{
				const tinygltf::Accessor& accessor = model.accessors[samp.output];
				const tinygltf::BufferView& bufferView = model.bufferViews[accessor.bufferView];
				const tinygltf::Buffer& buffer = model.buffers[bufferView.buffer];

				assert(accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT);

				const void* dataPtr = &buffer.data[accessor.byteOffset + bufferView.byteOffset];

				switch (accessor.type)
				{
				case TINYGLTF_TYPE_VEC3:
				{
					const glm::vec3* buf = static_cast<const glm::vec3*>(dataPtr);
					for (size_t index = 0; index < accessor.count; index++)
						sampler.outputsVec4.push_back(glm::vec4(buf[index], 0.0f));
					break;
				}
				case TINYGLTF_TYPE_VEC4:
				{
					const glm::vec4* buf = static_cast<const glm::vec4*>(dataPtr);
					for (size_t index = 0; index < accessor.count; index++)
						sampler.outputsVec4.push_back(buf[index]);
					break;
				}
				default:
				{
					std::cout << "[GltfImporter] Unknown type for animation sampler output" << std::endl;
					break;
				}
				}
			}
		}

		// Channels
		for (auto& source : anim.channels)
		{
			skeletonAnimation.channels.emplace_back();
			Animation::Channel& channel = skeletonAnimation.channels.back();

			if (source.target_path == "rotation")
				channel.path = Animation::Channel::PathType::ROTATION;
			if (source.target_path == "translation")
				channel.path = Animation::Channel::PathType::TRANSLATION;
			if (source.target_path == "scale")
				channel.path = Animation::Channel::PathType::SCALE;
			if (source.target_path == "weights")
			{
				std::cout << "[GltfImporter] Animated weights not supported, skipping channel" << std::endl;
				continue;
			}
			channel.samplerIndex = source.sampler;
			if (nodeToBone.find(source.target_node) != nodeToBone.end())
				channel.bone = nodeToBone[source.target_node];
			else
				std::cout << "[GltfImporter] Target node not found\n";
		}
		std::cout << "[GltfImporter] Imported " << skeletonAnimation.samplers.size() << " samplers and " << skeletonAnimation.channels.size() << " channels\n";
	}

	std::cout << "[GltfImporter] Imported " << skeleton.animations.size() << " animations\n";
	return true;
}

bool sf::GltfImporter::GenerateSkinnedMeshData(int id, Buffer::Layout vertexLayout, MeshData& meshData, SkeletonData& skeleton, int index)
{
	assert(id > -1 && id < models.size());
	assert(models[id] != nullptr);
	assert(vertexLayout.GetComponentInfo(Buffer::Component::BoneIndices) != nullptr);

	tinygltf::Model& model = *models[id];
	if (model.skins.size() <= index)
		return false;

	std::unordered_map<uint32_t, uint32_t> nodeToBone;
	if (!GenerateSkeleton(id, skeleton, index, nodeToBone))
		return false;
	if (!GenerateMeshDataInternal(id, vertexLayout, meshData, &nodeToBone, &model.skins[index]))
		return false;

	ImportCommon::RemoveUnusedBones(meshData, skeleton);
	return true;
}