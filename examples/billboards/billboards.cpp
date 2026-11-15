#include <imgui.h>

#include <Game.h>
#include <Math.hpp>
#include <Defaults.h>
#include <FileUtils.h>

#include <Renderer/Renderer.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Mesh.h>
#include <Components/Transform.h>
#include <Components/BitmapBillboard.h>
#include <Components/VectorBillboard.h>
#include <Importer/SvgImporter.h>

#include "../Viewer.hpp"

#define GRID_SIZE 12
#define GRID_SPACING 2.5f
#define SIZE_CIRCLE_SEGMENTS 64

namespace sf
{
	namespace Game
	{
		Scene scene;
		ExampleViewer viewer;

		Material monkeyMaterial;
		Entity monkey;
		Entity svgVectorBillboard, svgBitmapBillboard, wideBitmapBillboard;
		std::vector<Entity> gridBillboards;
		std::vector<glm::vec3> gridPositions;

		VectorGraphic svgVectorGraphic;
		Bitmap svgBitmap;
		Bitmap checkerBitmap;
		Bitmap wideCheckerBitmap;

		float svgSize = 1.0f;
		float gridSize = 0.8f;
		bool bobbing = true;
		bool showSizeCircles = true;

		/* Small squares alias a lot from far away without mipmaps, with a colored border to see the quad's edges */
		void CreateCheckerBitmap(Bitmap& bitmap, uint32_t width, uint32_t height, uint32_t squareSize)
		{
			bitmap.CreateSolid(DataType::u8, 4, width, height);
			for (uint32_t y = 0; y < height; y++)
			{
				for (uint32_t x = 0; x < width; x++)
				{
					uint8_t* pixel = bitmap.AccessPixel(glm::uvec2(x, y));
					bool border = x < squareSize || y < squareSize || x >= width - squareSize || y >= height - squareSize;
					bool white = ((x / squareSize) + (y / squareSize)) % 2 == 0;
					pixel[0] = border ? 255 : (white ? 255 : 0);
					pixel[1] = border ? 120 : (white ? 255 : 0);
					pixel[2] = border ? 0 : (white ? 255 : 0);
					pixel[3] = 255;
				}
			}
		}

		/* The billboard's 4 corners should touch this circle */
		void AddSizeCircle(const glm::vec3& center, float radius, const glm::vec3& color)
		{
			const Transform& cameraTransform = viewer.cameraObject.GetComponent<Transform>();
			glm::vec3 right = cameraTransform.Right() * radius;
			glm::vec3 up = cameraTransform.Up() * radius;
			for (uint32_t i = 0; i < SIZE_CIRCLE_SEGMENTS; i++)
			{
				float a = Math::Pi * 2.0f * (float) i / (float) SIZE_CIRCLE_SEGMENTS;
				float b = Math::Pi * 2.0f * (float) (i + 1) / (float) SIZE_CIRCLE_SEGMENTS;
				Renderer::Debug::AddLine(
					center + right * glm::cos(a) + up * glm::sin(a),
					center + right * glm::cos(b) + up * glm::sin(b), color);
			}
		}
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.windowTitle = "Billboards";
		id.clearColor = { 0.15f, 0.17f, 0.2f };
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({ "https://raw.githubusercontent.com/memononen/nanosvg/master/example/23.svg" }, "assets/examples/");

		viewer.Initialize(scene);
		viewer.cameraDistance = 6.0f;

		int svgId = SvgImporter::Load("assets/examples/23.svg");
		if (svgId > -1)
		{
			SvgImporter::GenerateVectorGraphic(svgId, svgVectorGraphic);
			SvgImporter::RenderToBitmap(svgId, svgBitmap);
		}
		CreateCheckerBitmap(checkerBitmap, 256, 256, 8);
		CreateCheckerBitmap(wideCheckerBitmap, 256, 128, 16);

		monkeyMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		monkeyMaterial.fragShaderFilePath = "assets/shaders/default.frag";
		monkey = scene.CreateEntity();
		monkey.AddComponent<Transform>();
		monkey.AddComponent<Mesh>(&Defaults::MeshDataMonkey(), &monkeyMaterial);

		/* The same svg as a vector and as a bitmap, and a wide bitmap between them whose corners show where the size circle is */
		svgVectorBillboard = scene.CreateEntity();
		svgVectorBillboard.AddComponent<Transform>().position = glm::vec3(-2.4f, 1.6f, 0.0f);
		svgVectorBillboard.AddComponent<VectorBillboard>(&svgVectorGraphic, svgSize);
		wideBitmapBillboard = scene.CreateEntity();
		wideBitmapBillboard.AddComponent<Transform>().position = glm::vec3(0.0f, 1.6f, 0.0f);
		wideBitmapBillboard.AddComponent<BitmapBillboard>(&wideCheckerBitmap, svgSize);
		svgBitmapBillboard = scene.CreateEntity();
		svgBitmapBillboard.AddComponent<Transform>().position = glm::vec3(2.4f, 1.6f, 0.0f);
		svgBitmapBillboard.AddComponent<BitmapBillboard>(&svgBitmap, svgSize);

		/* A grid going into the distance behind the monkey, mixing both kinds so they are sorted together */
		for (uint32_t z = 0; z < GRID_SIZE; z++)
		{
			for (uint32_t x = 0; x < GRID_SIZE; x++)
			{
				glm::vec3 position = glm::vec3(((float) x - (float) (GRID_SIZE - 1) * 0.5f) * GRID_SPACING, -1.0f, -2.0f - (float) z * GRID_SPACING);
				Entity billboard = scene.CreateEntity();
				billboard.AddComponent<Transform>().position = position;
				if ((x + z) % 3 == 0)
					billboard.AddComponent<VectorBillboard>(&svgVectorGraphic, gridSize);
				else
					billboard.AddComponent<BitmapBillboard>(&checkerBitmap, gridSize);
				gridBillboards.push_back(billboard);
				gridPositions.push_back(position);
			}
		}
	}

	void Game::Terminate()
	{
		for (Entity billboard : gridBillboards)
			scene.DestroyEntity(billboard);
		scene.DestroyEntity(svgVectorBillboard);
		scene.DestroyEntity(svgBitmapBillboard);
		scene.DestroyEntity(wideBitmapBillboard);
		scene.DestroyEntity(monkey);
		viewer.Terminate(scene);
		svgBitmap.Destroy();
		checkerBitmap.Destroy();
		wideCheckerBitmap.Destroy();
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
		viewer.UpdateCamera(deltaTime);

		svgVectorBillboard.GetComponent<VectorBillboard>().size = svgSize;
		svgBitmapBillboard.GetComponent<BitmapBillboard>().size = svgSize;
		wideBitmapBillboard.GetComponent<BitmapBillboard>().size = svgSize;
		for (uint32_t i = 0; i < gridBillboards.size(); i++)
		{
			Entity billboard = gridBillboards[i];
			if (billboard.HasComponent<VectorBillboard>())
				billboard.GetComponent<VectorBillboard>().size = gridSize;
			else
				billboard.GetComponent<BitmapBillboard>().size = gridSize;
			float bob = bobbing ? glm::sin(time * 2.0f + (float) i * 0.7f) * 0.25f : 0.0f;
			billboard.GetComponent<Transform>().position = gridPositions[i] + glm::vec3(0.0f, bob, 0.0f);
		}

		if (showSizeCircles)
		{
			AddSizeCircle(svgVectorBillboard.GetComponent<Transform>().position, svgSize, { 1.0f, 0.3f, 0.3f });
			AddSizeCircle(svgBitmapBillboard.GetComponent<Transform>().position, svgSize, { 1.0f, 0.3f, 0.3f });
			AddSizeCircle(wideBitmapBillboard.GetComponent<Transform>().position, svgSize, { 1.0f, 0.3f, 0.3f });
		}
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Billboards"))
			{
				ImGui::TextUnformatted("Top row: VectorBillboard, BitmapBillboard, BitmapBillboard");
				ImGui::DragFloat("Top row size", &svgSize, 0.01f, 0.05f, 10.0f);
				ImGui::DragFloat("Grid size", &gridSize, 0.01f, 0.05f, 10.0f);
				ImGui::Checkbox("Bobbing", &bobbing);
				ImGui::Checkbox("Show size circles", &showSizeCircles);
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
		viewer.ImGuiCall();
	}
}
