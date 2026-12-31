
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <iostream>
#include <fstream>

#include <Game.h>
#include <Math.hpp>
#include <Random.h>
#include <Input.h>
#include <MeshProcessor.h>
#include <FileUtils.h>

#include <Renderer/Renderer.h>

#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/ScreenCoordinates.h>
#include <Components/Text.h>
#include <Components/BitmapImage.h>
#include <Components/VectorImage.h>
#include <Importer/SvgImporter.h>


namespace sf
{
	namespace Game
	{
		Scene scene;
		Entity textA, textB, textC, bitmapImageTest, vectorImageTest;

		char textStringA[256];
		char textStringB[256];
		char textStringC[256];

		Bitmap testBitmap;
		VectorGraphic testVectorGraphic;

		void DownloadAssetDependencies(const std::vector<std::string>& urls, const std::string& targetPath)
		{
			for (const std::string& url : urls)
			{
				const std::string fileName = url.substr(url.find_last_of('/') + 1);
				std::ifstream f(targetPath + fileName);
				if (!f.good()) // download if file doesn't exist
				{
					std::string commandString = "curl " + url + " --output " + targetPath + fileName;
					system(commandString.c_str());
				}
			}
		}

		void DragAlignment(const char* label, Alignment& alignment)
		{
			int value = (int) alignment;
			ImGui::DragInt(label, &value, 0.2f);
			alignment = (Alignment) Math::Mod(value, 3);
		}
	}

	Game::InitData Game::GetInitData()
	{
		InitData id;
		id.clearColor = { 0.0f, 0.0f, 0.0f };
		return id;
	}

	void Game::Initialize(int argc, char** argv)
	{
		FileUtils::CreateFolder("assets/examples");
		FileUtils::DownloadFiles({
			"https://raw.githubusercontent.com/memononen/nanosvg/master/example/23.svg",
			"http://fonts.gstatic.com/s/abeezee/v11/mE5BOuZKGln_Ex0uYKpIaw.ttf",
			"https://fonts.gstatic.com/s/comicneue/v3/4UaHrEJDsxBrF37olUeDx63j5pN1MwI.ttf",
			"https://fonts.gstatic.com/s/nunitosans/v15/pe1kMImSLYBIv1o4X1M8cce4OdVisMz5nZRqy6cmmmU3t2FQWEAEOvV9wNvrwlNstMKW3Y6K5WMwXeVy3GboJ0kTHmqP92UnK_c.ttf"
			}, "assets/examples/");

		sprintf(textStringA, "Left aligned");
		sprintf(textStringB, "Right aligned");
		sprintf(textStringC, "Centered multiline\ntext");

		{
			textA = scene.CreateEntity();
			ScreenCoordinates& e_sc = textA.AddComponent<ScreenCoordinates>();
			e_sc.origin = { 0.0f, 0.0f };
			e_sc.offset = { 22.0f, 22.0f };
			Text& e_txt = textA.AddComponent<Text>();
			e_txt.color = { 1.0f, 1.0f, 1.0f, 1.0f };
			e_txt.fontPath = "assets/examples/mE5BOuZKGln_Ex0uYKpIaw.ttf";
			e_txt.string = textStringA;
			e_txt.size = 50.0f;
			e_txt.outlineColor = { 1.0f, 0.2f, 0.2f, 1.0f };
			e_txt.outlineWidth = 0.04f;
			e_txt.alignmentH = Alignment::Left;
			e_txt.alignmentV = Alignment::Top;
		}
		{
			textB = scene.CreateEntity();
			ScreenCoordinates& e_sc = textB.AddComponent<ScreenCoordinates>();
			e_sc.origin = { 1.0f, 1.0f };
			e_sc.offset = { -22.0f, -22.0f };
			Text& e_txt = textB.AddComponent<Text>();
			e_txt.color = { 1.0f, 1.0f, 1.0f, 1.0f };
			e_txt.fontPath = "assets/examples/4UaHrEJDsxBrF37olUeDx63j5pN1MwI.ttf";
			e_txt.string = textStringB;
			e_txt.size = 50.0f;
			e_txt.outlineColor = { 0.2f, 0.4f, 1.0f, 1.0f };
			e_txt.outlineWidth = 0.03f;
			e_txt.alignmentH = Alignment::Right;
			e_txt.alignmentV = Alignment::Bottom;
		}
		{
			textC = scene.CreateEntity();
			ScreenCoordinates& e_sc = textC.AddComponent<ScreenCoordinates>();
			e_sc.origin = { 0.5f, 0.5f };
			e_sc.offset = { 0.0f, 0.0f };
			Text& e_txt = textC.AddComponent<Text>();
			e_txt.color = { 1.0f, 1.0f, 1.0f, 1.0f };
			e_txt.fontPath = "assets/examples/pe1kMImSLYBIv1o4X1M8cce4OdVisMz5nZRqy6cmmmU3t2FQWEAEOvV9wNvrwlNstMKW3Y6K5WMwXeVy3GboJ0kTHmqP92UnK_c.ttf";
			e_txt.string = textStringC;
			e_txt.size = 50.0f;
			e_txt.outlineColor = { 0.1f, 0.8f, 0.3f, 1.0f };
			e_txt.outlineWidth = 0.0f;
			e_txt.alignmentH = Alignment::Center;
			e_txt.alignmentV = Alignment::Center;
		}

		{
			vectorImageTest = scene.CreateEntity();
			ScreenCoordinates& e_scbz = vectorImageTest.AddComponent<ScreenCoordinates>();
			e_scbz.origin = { 0.5f, 0.25f };
			e_scbz.offset = { 0, 0 };
			int svgId = SvgImporter::Load("assets/examples/23.svg");
			if (svgId > -1)
				SvgImporter::GenerateVectorGraphic(svgId, testVectorGraphic);
			VectorImage& e_bzi = vectorImageTest.AddComponent<VectorImage>(&testVectorGraphic);
			e_bzi.scale = 0.5f;
			e_bzi.alignmentH = Alignment::Center;
			e_bzi.alignmentV = Alignment::Center;

			bitmapImageTest = scene.CreateEntity();
			ScreenCoordinates& e_scbm = bitmapImageTest.AddComponent<ScreenCoordinates>();
			e_scbm.origin = { 0.5f, 0.75f };
			e_scbm.offset = { 0.0f, 0.0f };

			if (svgId > -1)
				SvgImporter::RenderToBitmap(svgId, testBitmap, 0.5f);
			BitmapImage& e_bmi = bitmapImageTest.AddComponent<BitmapImage>(&testBitmap);
			e_bmi.alignmentH = Alignment::Center;
			e_bmi.alignmentV = Alignment::Center;
		}
	}

	void Game::Terminate()
	{
		scene.DestroyEntity(textA);
		scene.DestroyEntity(textB);
		scene.DestroyEntity(textC);
		scene.DestroyEntity(bitmapImageTest);
		scene.DestroyEntity(vectorImageTest);
	}

	void Game::OnUpdate(float deltaTime, float time)
	{
	}

	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Text A"))
			{
				ImGui::DragFloat2("Origin", &textA.GetComponent<ScreenCoordinates>().origin.x, 0.01f);
				ImGui::DragInt2("Offset", &textA.GetComponent<ScreenCoordinates>().offset.x);
				ImGui::InputTextMultiline("String", textStringA, 256);
				ImGui::DragFloat("Size", &textA.GetComponent<Text>().size, 0.02f);
				DragAlignment("Horizontal alignment", textA.GetComponent<Text>().alignmentH);
				DragAlignment("Vertical alignment", textA.GetComponent<Text>().alignmentV);
				ImGui::ColorPicker4("Color", &textA.GetComponent<Text>().color.x);
				ImGui::DragFloat("Outline width", &textA.GetComponent<Text>().outlineWidth, 0.001f, 0.0f, 0.15f);
				ImGui::ColorPicker4("Outline color", &textA.GetComponent<Text>().outlineColor.x);
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Text B"))
			{
				ImGui::DragFloat2("Origin", &textB.GetComponent<ScreenCoordinates>().origin.x, 0.01f);
				ImGui::DragInt2("Offset", &textB.GetComponent<ScreenCoordinates>().offset.x);
				ImGui::InputTextMultiline("String", textStringB, 256);
				ImGui::DragFloat("Size", &textB.GetComponent<Text>().size, 0.02f);
				DragAlignment("Horizontal alignment", textB.GetComponent<Text>().alignmentH);
				DragAlignment("Vertical alignment", textB.GetComponent<Text>().alignmentV);
				ImGui::ColorPicker4("Color", &textB.GetComponent<Text>().color.x);
				ImGui::DragFloat("Outline width", &textB.GetComponent<Text>().outlineWidth, 0.001f, 0.0f, 0.15f);
				ImGui::ColorPicker4("Outline color", &textB.GetComponent<Text>().outlineColor.x);
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Text C"))
			{
				ImGui::DragFloat2("Origin", &textC.GetComponent<ScreenCoordinates>().origin.x, 0.01f);
				ImGui::DragInt2("Offset", &textC.GetComponent<ScreenCoordinates>().offset.x);
				ImGui::InputTextMultiline("String", textStringC, 256);
				ImGui::DragFloat("Size", &textC.GetComponent<Text>().size, 0.02f);
				DragAlignment("Horizontal alignment", textC.GetComponent<Text>().alignmentH);
				DragAlignment("Vertical alignment", textC.GetComponent<Text>().alignmentV);
				ImGui::ColorPicker4("Color", &textC.GetComponent<Text>().color.x);
				ImGui::DragFloat("Outline width", &textC.GetComponent<Text>().outlineWidth, 0.001f, 0.0f, 0.15f);
				ImGui::ColorPicker4("Outline color", &textC.GetComponent<Text>().outlineColor.x);
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Bitmap image"))
			{
				ImGui::DragFloat2("Origin", &bitmapImageTest.GetComponent<ScreenCoordinates>().origin.x, 0.01f);
				ImGui::DragInt2("Offset", &bitmapImageTest.GetComponent<ScreenCoordinates>().offset.x);
				DragAlignment("Horizontal alignment", bitmapImageTest.GetComponent<BitmapImage>().alignmentH);
				DragAlignment("Vertical alignment", bitmapImageTest.GetComponent<BitmapImage>().alignmentV);
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Vector image"))
			{
				ImGui::DragFloat2("Origin", &vectorImageTest.GetComponent<ScreenCoordinates>().origin.x, 0.01f);
				ImGui::DragInt2("Offset", &vectorImageTest.GetComponent<ScreenCoordinates>().offset.x);
				ImGui::DragFloat("Scale", &vectorImageTest.GetComponent<VectorImage>().scale, 0.01f, 0.01f, 100.0f);
				DragAlignment("Horizontal alignment", vectorImageTest.GetComponent<VectorImage>().alignmentH);
				DragAlignment("Vertical alignment", vectorImageTest.GetComponent<VectorImage>().alignmentV);
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
	}
}