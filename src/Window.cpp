#include "Window.h"

#ifdef SF_PLATFORM_WINDOWS
#include <windows.h>
#endif

#ifdef SF_USE_VULKAN
#define GLFW_INCLUDE_VULKAN
#endif
#include <GLFW/glfw3.h>

#include <iostream>
#include <cassert>

#include <Input.h>

std::unordered_map<GLFWwindow*, sf::Window*> sf::Window::windowMappingForCallbacks;

sf::Window::Window(const Game::InitData& gameInitData)
{
	if (!glfwInit())
	{
		std::cout << "[Window] Failed to create window\n";
		return;
	}
	title = gameInitData.windowTitle;
	size = gameInitData.windowSize;
	msaaCount = gameInitData.msaaCount;
	fullscreenEnabled = gameInitData.windowFullscreenEnabled;
	toolBarEnabled = gameInitData.toolBarEnabled;
	cursorEnabled = cursorRequired = gameInitData.cursorRequired;
	vsyncEnabled = gameInitData.vsyncEnabled;
	framebuffer.id = &framebufferId;
	framebuffer.size = &size;
	framebuffer.hasDepth = true;

#ifdef SF_USE_VULKAN
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
#endif
#ifdef SF_USE_OPENGL
	glfwWindowHint(GLFW_SAMPLES, msaaCount);
	glfwWindowHint(GLFW_STENCIL_BITS, 8); // masks the render targets inside the one being drawn
#ifdef SF_DEBUG
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, true);
#endif
#endif

	windowHandle = glfwCreateWindow(size.x, size.y, title.c_str(), fullscreenEnabled ? glfwGetPrimaryMonitor() : NULL, NULL);
	if (!windowHandle)
	{
		glfwTerminate();
		std::cout << "[Window] Failed to create window\n";
		return;
	}

#if SF_USE_VULKAN
	if (!glfwVulkanSupported())
	{
		std::cout << "[Window] Vulkan not supported\n";
		return;
	}
#endif

#ifdef SF_USE_OPENGL
	glfwMakeContextCurrent(windowHandle);
#endif
	glfwSetInputMode(windowHandle, GLFW_CURSOR, cursorEnabled ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);

	/* INPUT BINDINGS */
	glfwSetCursorPosCallback(windowHandle, CursorPositionCallback);
	glfwSetMouseButtonCallback(windowHandle, MouseButtonCallback);
	glfwSetKeyCallback(windowHandle, KeyCallback);
	glfwSetCharCallback(windowHandle, CharacterCallback);
	glfwSetScrollCallback(windowHandle, ScrollCallback);
	GLFWgamepadstate state;

	glfwSetFramebufferSizeCallback(windowHandle, WindowResizeCallback);
#ifdef SF_USE_OPENGL
	glfwSwapInterval(vsyncEnabled);
#endif
#ifdef SF_USE_VULKAN
	/* The swapchain needs the real framebuffer size, which can differ from the requested one (e.g. tiling window managers) */
	int framebufferWidth, framebufferHeight;
	glfwGetFramebufferSize(windowHandle, &framebufferWidth, &framebufferHeight);
	size = glm::uvec2(framebufferWidth, framebufferHeight);
#endif

	windowMappingForCallbacks[windowHandle] = this;
	Input::UpdateCursorEnabled(cursorEnabled);

	this->title = title;
	this->size = size;
	this->fullscreenEnabled = fullscreenEnabled;
	this->cursorEnabled = cursorEnabled;
	this->vsyncEnabled = vsyncEnabled;
}

sf::Window::~Window()
{
	glfwDestroyWindow(windowHandle);
}

void sf::Window::PollEvents()
{
	glfwPollEvents();
	uint32_t gamepadPresentBitmask = 0u;
	for (uint32_t joystick = GLFW_JOYSTICK_1; joystick <= GLFW_JOYSTICK_LAST; joystick++)
	{
		if (!glfwJoystickIsGamepad(joystick))
			continue;
		gamepadPresentBitmask |= (1u << joystick);
		glfwGetGamepadState(joystick, (GLFWgamepadstate*)Input::GetGamepadState(joystick));
	}
	Input::UpdateGamepadPresentBitmask(gamepadPresentBitmask);
}

void sf::Window::SwapBuffers()
{
#ifdef SF_USE_OPENGL
	glfwSwapBuffers(windowHandle);
#endif
	/* Vulkan backends present from the renderer */
}

double sf::Window::GetTime()
{
	return glfwGetTime();
}

bool sf::Window::ShouldClose()
{
	return glfwWindowShouldClose(windowHandle);
}

void sf::Window::SetFullScreenEnabled(bool enabled)
{
	if (fullscreenEnabled == enabled)
		return;

	fullscreenEnabled = enabled;
	static int xpos, ypos, width, height, monitorCount, monitorxpos, monitorypos;
	if (fullscreenEnabled)
	{
		// backup window position and window size
		glfwGetWindowPos(windowHandle, &xpos, &ypos);
		glfwGetWindowSize(windowHandle, &width, &height);

		// get resolution of monitor
		GLFWmonitor* targetMonitor = glfwGetPrimaryMonitor();
		GLFWmonitor** monitorList = glfwGetMonitors(&monitorCount);
		float minMonitorDistance = std::numeric_limits<float>::infinity();
		for (int i = 0; i < monitorCount; i++)
		{
			glfwGetMonitorPos(monitorList[i], &monitorxpos, &monitorypos);
			float distance = glm::distance(glm::vec2(xpos, ypos), glm::vec2(monitorxpos, monitorypos));
			if (distance < minMonitorDistance)
			{
				minMonitorDistance = distance;
				targetMonitor = monitorList[i];
			}
		}
		const GLFWvidmode* mode = glfwGetVideoMode(targetMonitor);

		// switch to full screen
		glfwSetWindowMonitor(windowHandle, targetMonitor, 0, 0, mode->width, mode->height, 0);
	}
	else
	{
		// restore last window size and position
		glfwSetWindowMonitor(windowHandle, nullptr, xpos, ypos, width, height, 0);
	}
	Input::UpdateFullScreenEnabled();
}

void sf::Window::SetVsyncEnabled(bool enabled)
{
	vsyncEnabled = enabled;
#ifdef SF_USE_OPENGL
	glfwSwapInterval(vsyncEnabled);
#endif
}

void sf::Window::SetToolBarEnabled(bool enabled)
{
	toolBarEnabled = enabled;
	bool cursorShouldBeEnabled = toolBarEnabled || cursorRequired;
	if (cursorEnabled == cursorShouldBeEnabled)
		return;
	cursorEnabled = cursorShouldBeEnabled;
	glfwSetInputMode(windowHandle, GLFW_CURSOR, cursorEnabled ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
	Input::UpdateCursorEnabled(cursorEnabled);
}

void sf::Window::SetCursorRequired(bool enabled)
{
	cursorRequired = enabled;
	bool cursorShouldBeEnabled = toolBarEnabled || cursorRequired;
	if (cursorEnabled == cursorShouldBeEnabled)
		return;
	cursorEnabled = cursorShouldBeEnabled;
	glfwSetInputMode(windowHandle, GLFW_CURSOR, cursorEnabled ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
	Input::UpdateCursorEnabled(cursorEnabled);
}

#ifdef SF_PLATFORM_WINDOWS
void sf::Window::HandleImGuiViewports(void(*updatePlatformWindows)(), void(*renderPlatformWindows)(void*, void*))
{
	contextBackup = glfwGetCurrentContext();
	updatePlatformWindows();
	renderPlatformWindows(nullptr, nullptr);
	glfwMakeContextCurrent(contextBackup);
}
#endif

#ifdef SF_USE_OPENGL
bool sf::Window::ImGuiInitForOpenGL(bool(*initForOpenGL)(GLFWwindow*, bool))
{
	return initForOpenGL(windowHandle, true);
}
void* sf::Window::GetOpenGlFunctionAddress() const
{
	return (void*) glfwGetProcAddress;
}
#endif

#ifdef SF_USE_VULKAN
bool sf::Window::ImGuiInitForVulkan(bool(*initForVulkan)(GLFWwindow*, bool))
{
	return initForVulkan(windowHandle, true);
}
const char** sf::Window::GetVulkanExtensions(uint32_t& extensionCount) const
{
	return glfwGetRequiredInstanceExtensions(&extensionCount);
}
VkResult sf::Window::CreateVulkanSurface(VkInstance instance, VkSurfaceKHR& surfaceOut) const
{
	VkResult surfaceCreationResult = glfwCreateWindowSurface(instance, windowHandle, nullptr, &surfaceOut);
	if (surfaceCreationResult != VK_SUCCESS)
		std::cout << "[Window] Failed to create surface on glfw window\n";
	return surfaceCreationResult;
}
#endif

void sf::Window::CursorPositionCallback(double xpos, double ypos)
{
	sf::Input::UpdateMousePosition(xpos, ypos);
}

void sf::Window::MouseButtonCallback(int button, int action, int mods)
{
	sf::Input::UpdateMouseButtons(button, action);
}

void sf::Window::KeyCallback(int key, int scancode, int action, int mods)
{
	sf::Input::UpdateKeyboard(key, action);
}

void sf::Window::CharacterCallback(uint32_t codepoint)
{
	sf::Input::UpdateCharacter(codepoint);
}

void sf::Window::ScrollCallback(double xoffset, double yoffset)
{
	sf::Input::UpdateMouseScroll(xoffset, yoffset);
}

void sf::Window::WindowResizeCallback(int width, int height)
{
	// height can be zero
	size.x = width;
	size.y = height;
}

void sf::Window::Terminate()
{
	glfwTerminate();
}

void sf::Window::CursorPositionCallback(GLFWwindow* window, double xpos, double ypos) { windowMappingForCallbacks[window]->CursorPositionCallback(xpos, ypos); }
void sf::Window::MouseButtonCallback(GLFWwindow* window, int button, int action, int mods) { windowMappingForCallbacks[window]->MouseButtonCallback(button, action, mods); }
void sf::Window::KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods) { windowMappingForCallbacks[window]->KeyCallback(key, scancode, action, mods); }
void sf::Window::CharacterCallback(GLFWwindow* window, uint32_t codepoint) { windowMappingForCallbacks[window]->CharacterCallback(codepoint); }
void sf::Window::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) { windowMappingForCallbacks[window]->ScrollCallback(xoffset, yoffset); }
void sf::Window::WindowResizeCallback(GLFWwindow* window, int width, int height) { windowMappingForCallbacks[window]->WindowResizeCallback(width, height); }