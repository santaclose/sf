#include <GLFW/glfw3.h>
#include <imgui.h>
#include <iostream>
#include <fstream>

#include <Defaults.h>
#include <Game.h>
#include <MeshProcessor.h>
#include <Math.hpp>
#include <Input.h>
#include <FileUtils.h>

#include <Renderer/Renderer.h>

#include <Importer/GltfImporter.h>
#include <Importer/ObjImporter.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Mesh.h>
#include <Components/Camera.h>
#include <Components/Transform.h>

#include "../Viewer.hpp"

#define MODEL_ROTATION_SENSITIVITY 10.0
#define MODEL_OFFSET 50.0

namespace sf
{
	namespace Game
	{
		Scene scene;
		ExampleViewer viewer;
		std::vector<Entity> galleryObjects;

		glm::quat modelRotation;
		float modelRotationY;

		bool rotationEnabled;

		Material meshMaterial;
		SkeletonData* skeletons;
		MeshData* meshes;
		int* currentAnimation;

		int selectedModel;

		Buffer::Layout vertexLayout = Buffer::Layout({
			Buffer::Component::Position,
			Buffer::Component::Normal,
			Buffer::Component::BoneIndices,
			Buffer::Component::BoneWeights
		});

		void GalleryChange(bool next)
		{
			int prevModel = selectedModel;
			selectedModel += next ? 1 : -1;
			selectedModel = Math::Mod(selectedModel, (int)galleryObjects.size());
			galleryObjects[prevModel].SetEnabled(false);
			galleryObjects[selectedModel].SetEnabled(true);
		}

		void AnimationChange(bool next)
		{
			currentAnimation[selectedModel] = Math::Mod(currentAnimation[selectedModel] + (next ? 1 : -1), skeletons[selectedModel].m_animations.size());
			for (int i = 0; i < skeletons[selectedModel].m_nodes.size(); i++)
				skeletons[selectedModel].m_nodes[i].single.weight = i == currentAnimation[selectedModel] ? 1.0f : 0.0f;
		}
	}

	Game::InitData Game::GetInitData()
	{
		return InitData();
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({
			"https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/master/2.0/Fox/glTF-Binary/Fox.glb",
			"https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/master/2.0/BrainStem/glTF-Binary/BrainStem.glb"
			}, "assets/examples/");

		modelRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		modelRotationY = 0.0f;
		rotationEnabled = false;
		selectedModel = 0;

		viewer.Initialize(scene);
		meshMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		meshMaterial.fragShaderFilePath = "assets/shaders/default.frag";

		int gltfid;
		skeletons = new SkeletonData[2];
		meshes = new MeshData[2];
		currentAnimation = new int[2];
		memset(currentAnimation, 0, sizeof(int) * 2);
		{
			galleryObjects.push_back(scene.CreateEntity());
			Transform& e_t = galleryObjects.back().AddComponent<Transform>();

			gltfid = GltfImporter::Load("assets/examples/Fox.glb");
			GltfImporter::GenerateSkeleton(gltfid, skeletons[0]);
			GltfImporter::GenerateMeshData(gltfid, vertexLayout, meshes[0]);
			MeshProcessor::RemoveUnusedBones(meshes[0], skeletons[0]);
			MeshProcessor::ComputeNormals(meshes[0]);
			{
				Transform foxImportTransform;
				foxImportTransform.scale = 0.025f;
				foxImportTransform.position.y = -1.0f;
				MeshProcessor::TransformMesh(meshes[0], foxImportTransform);
				MeshProcessor::TransformSkeleton(skeletons[0], foxImportTransform);
			}
			SkinnedMesh& objectMesh = galleryObjects.back().AddComponent<SkinnedMesh>(&(meshes[0]), &(skeletons[0]), &meshMaterial);
			for (int i = 0; i < skeletons[0].m_animations.size(); i++)
				skeletons[0].AddNodeSingle(skeletons[0].m_animations[i].name);
			skeletons[0].SetAnimate(true);
		}
		{
			galleryObjects.push_back(scene.CreateEntity());
			Transform& e_t = galleryObjects.back().AddComponent<Transform>();

			gltfid = GltfImporter::Load("assets/examples/BrainStem.glb");
			GltfImporter::GenerateSkeleton(gltfid, skeletons[1]);
			GltfImporter::GenerateMeshData(gltfid, vertexLayout, meshes[1]);
			MeshProcessor::RemoveUnusedBones(meshes[1], skeletons[1]);
			{
				Transform brainStemImportTransform;
				brainStemImportTransform.rotation = glm::quat(glm::vec3(glm::radians(-90.0f), 0.0f, 0.0f));
				brainStemImportTransform.scale = 1.7f;
				brainStemImportTransform.position.y = -1.5f;
				MeshProcessor::TransformMesh(meshes[1], brainStemImportTransform);
				MeshProcessor::TransformSkeleton(skeletons[1], brainStemImportTransform);
			}
			SkinnedMesh& objectMesh = galleryObjects.back().AddComponent<SkinnedMesh>(&(meshes[1]), &(skeletons[1]), &meshMaterial);
			for (int i = 0; i < skeletons[1].m_animations.size(); i++)
				skeletons[1].AddNodeSingle(skeletons[1].m_animations[i].name);
			skeletons[1].SetAnimate(true);
		}

		for (int i = 0; i < galleryObjects.size(); i++)
			galleryObjects[i].SetEnabled(i == selectedModel);
	}

	void Game::Terminate()
	{
		delete[] meshes;
		delete[] skeletons;
		delete[] currentAnimation;
		for (Entity e : galleryObjects)
			scene.DestroyEntity(e);
		galleryObjects.clear();
		viewer.Terminate(scene);
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		viewer.UpdateCamera(deltaTime);

		if (Input::KeyDown(Input::KeyCode::Space))
			rotationEnabled = !rotationEnabled;
		else if (Input::KeyDown(Input::KeyCode::Right))
			GalleryChange(true);
		else if (Input::KeyDown(Input::KeyCode::Left))
			GalleryChange(false);
		else if (Input::KeyDown(Input::KeyCode::KP5))
			skeletons[selectedModel].SetAnimate(!skeletons[selectedModel].GetAnimate());
		else if (Input::KeyDown(Input::KeyCode::KP6))
			AnimationChange(true);
		else if (Input::KeyDown(Input::KeyCode::KP4))
			AnimationChange(false);

		if (skeletons[selectedModel].GetAnimate())
			skeletons[selectedModel].UpdateAnimation(deltaTime);

		modelRotationY += Input::MousePosDeltaX() * MOUSE_SENSITIVITY * MODEL_ROTATION_SENSITIVITY * (Input::MouseButton(0) ? 1.0f : 0.0f);
		modelRotationY = glm::mix(modelRotationY, 0.0f, deltaTime * 7.0f);
		modelRotation = glm::quat(glm::vec3(0.0f, modelRotationY * deltaTime, 0.0f));
		if (rotationEnabled)
			modelRotation *= glm::quat(glm::vec3(0.0f, 1.5f * deltaTime, 0.0f));

		Transform& objectTransform = galleryObjects[selectedModel].GetComponent<Transform>();
		objectTransform.rotation = modelRotation * objectTransform.rotation;
	}
	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Gallery"))
			{
				if (ImGui::MenuItem("Previous", "Left arrow")) { GalleryChange(false); }
				if (ImGui::MenuItem("Next", "Right arrow")) { GalleryChange(true); }
				if (ImGui::MenuItem("Toggle rotation", "Space")) { rotationEnabled = !rotationEnabled; }
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Animation"))
			{
				if (ImGui::MenuItem("Animate", "NumPad5")) { skeletons[selectedModel].SetAnimate(!skeletons[selectedModel].GetAnimate()); }
				if (ImGui::MenuItem("Previous", "NumPad4")) { AnimationChange(false); }
				if (ImGui::MenuItem("Next", "NumPad6")) { AnimationChange(true); }
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
		viewer.ImGuiCall();
	}
}