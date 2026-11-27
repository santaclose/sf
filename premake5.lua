newoption
{
	trigger = "renderer",
	value = "API",
	description = "Rendering backend to build",
	allowed = {
		{ "opengl", "OpenGL 4.6" },
		{ "nvrhi", "NVRHI (Vulkan)" }
	},
	default = "opengl"
}
useNvrhi = _OPTIONS["renderer"] == "nvrhi"

workspace "sf"
	architecture "x64"
	startproject "sf"
	multiprocessorcompile "On"

	configurations
	{
		"Debug",
		"Release"
	}

outputdir = "%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"
if useNvrhi then
	outputdir = outputdir .. "-nvrhi"
end

-- Projects
group "Dependencies"
	include "vendor/glfw"
	include "vendor/Glad"
	include "vendor/imgui"

if useNvrhi then
project "nvrhi"
	kind "StaticLib"
	language "C++"
	cppdialect "C++20"
	staticruntime "on"

	targetdir ("bin/" .. outputdir .. "/%{prj.name}")
	objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

	files
	{
		"vendor/nvrhi/include/**.h",
		"vendor/nvrhi/src/common/*.cpp",
		"vendor/nvrhi/src/validation/*.cpp",
		"vendor/nvrhi/src/vulkan/*.cpp"
	}
	removefiles { "vendor/nvrhi/src/common/dxgi-format.cpp" }

	includedirs { "vendor/nvrhi/include" }
	defines { "NVRHI_WITH_AFTERMATH=0" }

	filter "configurations:Debug"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		runtime "Release"
		optimize "on"
end

group ""

project "sf"
	kind "ConsoleApp"
	language "C++"
	cppdialect "C++20"
	staticruntime "on"

	targetdir ("bin/" .. outputdir .. "/%{prj.name}")
	objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

	files
	{
		-- one example project
		"examples/thirdperson/**.h",
		"examples/thirdperson/**.hpp",
		"examples/thirdperson/**.cpp",

		"src/**.h",
		"src/**.hpp",
		"src/**.cpp",
		"user/**.h",
		"user/**.hpp",
		"user/**.cpp",
		"vendor/stb/**.h",
		"vendor/glm/glm/**.hpp",
		"vendor/glm/glm/**.inl",
		"vendor/nanosvg/*.cpp",
		"vendor/imnodes/imnodes.cpp",
		"vendor/meshoptimizer/src/simplifier.cpp",
		"vendor/meshoptimizer/src/indexgenerator.cpp",
		"vendor/meshoptimizer/src/vcacheoptimizer.cpp",
		"vendor/meshoptimizer/src/vfetchoptimizer.cpp",
		"vendor/meshoptimizer/src/remesher.cpp",
		"vendor/slughorn/slughorn/slughorn.cpp",
		"vendor/vendor.cpp"
	}

	defines
	{
		"GLFW_INCLUDE_NONE",
		"_CRT_SECURE_NO_WARNINGS"
	}

	includedirs
	{
		"src",
		"vendor/",
		"vendor/glfw/include",
		"vendor/Glad/include",
		"vendor/glm",
		"vendor/stb",
		"vendor/tinygltf",
		"vendor/gli/gli",
		"vendor/entt/src/entt",
		"vendor/nanosvg",
		"vendor/imgui",
		"vendor/orangeduck",
		"vendor/imnodes",
		"vendor/meshoptimizer/src",
		"vendor/slughorn",
		"vendor/miniaudio"
	}

	links 
	{ 
		"glfw",
		"ImGui",
		-- "opengl32"
	}

	if useNvrhi then
		defines { "SF_USE_NVRHI", "SF_USE_VULKAN" }
		includedirs { "vendor/nvrhi/include" }
		links { "nvrhi", "vulkan", "glslang", "glslang-default-resource-limits" }
		removefiles { "src/Renderer/Gl/**" }
	else
		defines { "SF_USE_OPENGL" }
		links { "Glad" }
		removefiles { "src/Renderer/Nvrhi/**" }
	end

	filter "system:Windows"
		systemversion "latest"

		defines
		{
			"SF_PLATFORM_WINDOWS"
		}
		links { "ws2_32" }

	filter "system:Unix"
		system "linux"
		systemversion "latest"
		defines
		{
			"SF_PLATFORM_LINUX"
		}
		-- miniaudio loads the audio backends at runtime
		links { "dl", "pthread", "m" }

	filter "configurations:Debug"
		defines "SF_DEBUG"
		runtime "Debug"
		symbols "on"

	filter "configurations:Release"
		defines "SF_RELEASE"
		runtime "Release"
		optimize "on"

	filter { "action:gmake" }
		buildoptions { "-fopenmp" }
		linkoptions { "-fopenmp" }

	filter { "action:vs2022" }
		buildoptions { "/openmp" }