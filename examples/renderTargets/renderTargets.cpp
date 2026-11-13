#include <imgui.h>

#include <Game.h>
#include <Defaults.h>
#include <Input.h>

#include <Renderer/Renderer.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Camera.h>
#include <Components/Mesh.h>
#include <Components/Transform.h>

#define GRID_SIZE 7
#define GRID_SPACING 3.0f
#define ORBIT_RADIUS 14.0f
#define ORBIT_SPEED 0.3f
#define TOP_VIEW_HEIGHT 16.0f

/* Two render targets on the window framebuffer, a small one inside the big one.
All render targets are cleared first and then every camera draws. In OpenGL the big view
can draw over the small one and their depth values get compared against each other,
NVRHI masks the small one with the stencil buffer while the big one draws */

namespace sf
{
	namespace Game
	{
		Scene scene;
		Entity e_cameraA, e_cameraB;
		std::vector<Entity> monkeys;

		Material monkeyMaterial;

		uint32_t insetRenderTargetId;
		bool swapCameras = false;
		bool outerViewEnabled = true;
		bool insetViewEnabled = true;
		float orbitAngle = 0.0f;
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.windowTitle = "Render targets";
		id.clearColor = { 0.95f, 0.95f, 0.95f };
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		monkeyMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		monkeyMaterial.fragShaderFilePath = "assets/shaders/defaultFlat.frag";

		for (int x = 0; x < GRID_SIZE; x++)
		{
			for (int z = 0; z < GRID_SIZE; z++)
			{
				monkeys.push_back(scene.CreateEntity());
				Transform& t = monkeys.back().AddComponent<Transform>();
				t.position = glm::vec3((x - GRID_SIZE / 2) * GRID_SPACING, 0.0f, (z - GRID_SIZE / 2) * GRID_SPACING);
				monkeys.back().AddComponent<Mesh>(&Defaults::MeshDataMonkey(), &monkeyMaterial);
			}
		}

		/* The inset sits in the middle of the window */
		std::vector<Renderer::RenderTarget>& renderTargets = Renderer::GetRenderTargets();
		renderTargets.push_back(renderTargets[0]);
		Renderer::RenderTarget& inset = renderTargets.back();
		inset.topLeftOrigin = { 0.3f, 0.3f };
		inset.topLeftOffset = { 0, 0 };
		inset.bottomRightOrigin = { 0.7f, 0.7f };
		inset.bottomRightOffset = { 0, 0 };
		inset.clearColor = { 0.4f, 0.6f, 0.9f };
		insetRenderTargetId = (uint32_t) renderTargets.size() - 1;

		e_cameraA = scene.CreateEntity();
		e_cameraB = scene.CreateEntity();
		for (Entity e : { e_cameraA, e_cameraB })
		{
			Camera& c = e.AddComponent<Camera>();
			c.perspective = true;
			c.fieldOfView = glm::radians(60.0f);
			c.nearClippingPlane = 0.1f;
			c.farClippingPlane = 100.0f;
			e.AddComponent<Transform>();
		}
	}

	void Game::Terminate()
	{
		for (Entity e : monkeys)
			scene.DestroyEntity(e);
		monkeys.clear();
		scene.DestroyEntity(e_cameraA);
		scene.DestroyEntity(e_cameraB);
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		if (Input::KeyDown(Input::KeyCode::Space))
			swapCameras = !swapCameras;

		/* Both entities stay in the same order in the scene, swapping their roles swaps which view draws first */
		Entity e_outer = swapCameras ? e_cameraB : e_cameraA;
		Entity e_inset = swapCameras ? e_cameraA : e_cameraB;
		e_outer.GetComponent<Camera>().renderTargetId = outerViewEnabled ? 0 : ~0;
		e_inset.GetComponent<Camera>().renderTargetId = insetViewEnabled ? insetRenderTargetId : ~0;

		orbitAngle += deltaTime * ORBIT_SPEED;
		Transform& t_outer = e_outer.GetComponent<Transform>();
		t_outer.position = glm::vec3(glm::cos(orbitAngle) * ORBIT_RADIUS, 6.0f, glm::sin(orbitAngle) * ORBIT_RADIUS);
		t_outer.LookAt(glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

		/* The inset looks straight down at the grid, close enough for it to fill most of the rectangle */
		Transform& t_inset = e_inset.GetComponent<Transform>();
		t_inset.position = glm::vec3(0.0f, TOP_VIEW_HEIGHT, 0.0f);
		t_inset.LookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f));

		for (uint32_t i = 0; i < monkeys.size(); i++)
			monkeys[i].GetComponent<Transform>().rotation = glm::quat(glm::vec3(0.0f, time + i * 0.4f, 0.0f));
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Render targets"))
			{
				ImGui::MenuItem("Outer view", nullptr, &outerViewEnabled);
				ImGui::MenuItem("Inset view", nullptr, &insetViewEnabled);
				ImGui::MenuItem("Swap camera draw order", "Space", &swapCameras);
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
	}
}
