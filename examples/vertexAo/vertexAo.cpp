#include <GLFW/glfw3.h>
#include <imgui.h>
#include <iostream>
#include <fstream>

#include <Game.h>
#include <Math.hpp>
#include <Random.h>
#include <Input.h>
#include <MeshProcessor.h>
#include <AmbientOcclusion.h>
#include <FileUtils.h>

#include <Renderer/Renderer.h>

#include <Importer/GltfImporter.h>
#include <Importer/ObjImporter.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Camera.h>
#include <Components/Mesh.h>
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

		MeshData* sampleMeshes;
		Material aoMaterial;

		int selectedModel;

		Buffer::Layout meshVertexBufferLayout = Buffer::Layout({
			Buffer::Component::Position,
			Buffer::Component::AO
		});

		void GalleryChange(bool next)
		{
			int prevModel = selectedModel;
			selectedModel += next ? 1 : -1;
			selectedModel = Math::Mod(selectedModel, (int)galleryObjects.size());
			galleryObjects[prevModel].SetEnabled(false);
			galleryObjects[selectedModel].SetEnabled(true);
		}
	}

	Game::InitData Game::GetInitData()
	{
		return InitData();
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({ "https://casual-effects.com/g3d/data10/research/model/bunny/bunny.zip" }, "assets/examples/");

		modelRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		modelRotationY = 0.0f;
		rotationEnabled = false;
		selectedModel = 0;

		viewer.Initialize(scene);

		aoMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		aoMaterial.fragShaderFilePath = "assets/shaders/vertexAo.frag";

		std::vector<std::string> meshFilePaths = { "assets/examples/bunny/bunny.obj", "assets/meshes/monke.obj" };
		sampleMeshes = new MeshData[meshFilePaths.size()];
		for (int i = 0; i < meshFilePaths.size(); i++)
		{
			std::string& filePath = meshFilePaths[i];
			galleryObjects.push_back(scene.CreateEntity());

			int objid = ObjImporter::Load(filePath);
			ObjImporter::GenerateMeshData(objid, meshVertexBufferLayout, sampleMeshes[i]);
			VoxelVolumeData vv;
			vv.BuildFromMesh(sampleMeshes[i], 0.01f);
			AmbientOcclusion::ComputeVertexAmbientOcclusion(sampleMeshes[i], &vv);

			Transform& e_t = galleryObjects.back().AddComponent<Transform>();
			if (i == 0)
				e_t.position += glm::vec3(0.3f, -0.6f, 0.0f);

			Mesh& objectMesh = galleryObjects.back().AddComponent<Mesh>(&sampleMeshes[i], &aoMaterial);

			if (i != selectedModel)
				galleryObjects[i].SetEnabled(false);
		}
	}

	void Game::Terminate()
	{
		delete[] sampleMeshes;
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
			ImGui::EndMainMenuBar();
		}
		viewer.ImGuiCall();
	}
}