#include "NvrhiContext.h"

#include <iostream>
#include <vector>
#include <deque>
#include <unordered_map>
#include <cstring>
#include <cassert>

#include <nvrhi/vulkan.h>
#include <nvrhi/validation.h>
#include <vulkan/vulkan.h>

/* NVRHI uses vulkan.hpp with a dynamic dispatcher, static builds have to provide its storage */
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

#define MAX_FRAMES_IN_FLIGHT 2

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		struct MessageCallback : public nvrhi::IMessageCallback
		{
			void message(nvrhi::MessageSeverity severity, const char* messageText) override
			{
				switch (severity)
				{
				case nvrhi::MessageSeverity::Info:
					std::cout << "[Nvrhi] " << messageText << std::endl;
					break;
				case nvrhi::MessageSeverity::Warning:
					std::cout << "[Nvrhi] Warning: " << messageText << std::endl;
					break;
				case nvrhi::MessageSeverity::Error:
					std::cout << "[Nvrhi] Error: " << messageText << std::endl;
					break;
				case nvrhi::MessageSeverity::Fatal:
					std::cout << "[Nvrhi] Fatal: " << messageText << std::endl;
					assert(false);
					break;
				}
			}
		};

		struct Context
		{
			const Window* window = nullptr;
			uint32_t windowSampleCount = 1;

			VkInstance instance = VK_NULL_HANDLE;
			VkSurfaceKHR surface = VK_NULL_HANDLE;
			VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
			VkDevice device = VK_NULL_HANDLE;
			VkQueue queue = VK_NULL_HANDLE;
			uint32_t queueFamily = 0;
			std::vector<const char*> instanceExtensions;
			std::vector<const char*> deviceExtensions;

			MessageCallback messageCallback;
			nvrhi::DeviceHandle nvrhiDevice; // wrapped by the validation layer in debug builds
			nvrhi::RefCountPtr<nvrhi::vulkan::IDevice> vulkanDevice; // for the queue semaphore calls the wrapper does not expose
			nvrhi::CommandListHandle commandList;

			VkSwapchainKHR swapchain = VK_NULL_HANDLE;
			nvrhi::Format swapchainFormat = nvrhi::Format::UNKNOWN;
			glm::uvec2 swapchainSize = { 0, 0 };
			bool swapchainVsync = true;
			bool swapchainOutdated = false;
			std::vector<nvrhi::TextureHandle> swapchainTextures;
			std::vector<nvrhi::FramebufferHandle> swapchainFramebuffers;
			std::vector<VkSemaphore> acquireSemaphores;
			std::vector<VkSemaphore> presentSemaphores;
			uint32_t acquireSemaphoreIndex = 0;
			uint32_t swapchainIndex = 0;

			std::deque<nvrhi::EventQueryHandle> framesInFlight;
			std::vector<nvrhi::EventQueryHandle> queryPool;
			bool frameActive = false;
			bool offscreenWorkActive = false;
			uint64_t frameIndex = 0;

			std::unordered_map<uint32_t, Surface> surfaces;
			uint32_t nextSurfaceId = WindowSurfaceId + 1;
		};
		Context* ctx = nullptr;

		bool HasLayer(const char* name)
		{
			uint32_t count = 0;
			vkEnumerateInstanceLayerProperties(&count, nullptr);
			std::vector<VkLayerProperties> layers(count);
			vkEnumerateInstanceLayerProperties(&count, layers.data());
			for (const VkLayerProperties& layer : layers)
				if (strcmp(layer.layerName, name) == 0)
					return true;
			return false;
		}

		bool CreateInstance()
		{
			uint32_t glfwExtensionCount = 0;
			const char** glfwExtensions = ctx->window->GetVulkanExtensions(glfwExtensionCount);
			if (glfwExtensions == nullptr)
			{
				std::cout << "[Nvrhi] Vulkan is not available for this window" << std::endl;
				return false;
			}
			ctx->instanceExtensions.assign(glfwExtensions, glfwExtensions + glfwExtensionCount);

			std::vector<const char*> layers;
#ifdef SF_DEBUG
			if (HasLayer("VK_LAYER_KHRONOS_validation"))
				layers.push_back("VK_LAYER_KHRONOS_validation");
			else
				std::cout << "[Nvrhi] VK_LAYER_KHRONOS_validation not found, only NVRHI validation is enabled" << std::endl;
#endif

			VkApplicationInfo applicationInfo = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
			applicationInfo.pApplicationName = "sf";
			applicationInfo.pEngineName = "sf";
			applicationInfo.apiVersion = VK_API_VERSION_1_3;

			VkInstanceCreateInfo createInfo = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
			createInfo.pApplicationInfo = &applicationInfo;
			createInfo.enabledExtensionCount = (uint32_t) ctx->instanceExtensions.size();
			createInfo.ppEnabledExtensionNames = ctx->instanceExtensions.data();
			createInfo.enabledLayerCount = (uint32_t) layers.size();
			createInfo.ppEnabledLayerNames = layers.data();

			if (vkCreateInstance(&createInfo, nullptr, &ctx->instance) != VK_SUCCESS)
			{
				std::cout << "[Nvrhi] Failed to create Vulkan instance" << std::endl;
				return false;
			}
			VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddr);
			VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Instance(ctx->instance));
			return ctx->window->CreateVulkanSurface(ctx->instance, ctx->surface) == VK_SUCCESS;
		}

		bool PickPhysicalDevice()
		{
			uint32_t count = 0;
			vkEnumeratePhysicalDevices(ctx->instance, &count, nullptr);
			std::vector<VkPhysicalDevice> physicalDevices(count);
			vkEnumeratePhysicalDevices(ctx->instance, &count, physicalDevices.data());

			int bestScore = -1;
			for (VkPhysicalDevice physicalDevice : physicalDevices)
			{
				VkPhysicalDeviceProperties properties;
				vkGetPhysicalDeviceProperties(physicalDevice, &properties);
				if (properties.apiVersion < VK_API_VERSION_1_3)
					continue;

				VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
				VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
				features12.pNext = &features13;
				VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				features.pNext = &features12;
				vkGetPhysicalDeviceFeatures2(physicalDevice, &features);
				if (!features13.dynamicRendering || !features13.synchronization2 || !features12.timelineSemaphore)
					continue;

				uint32_t queueFamilyCount = 0;
				vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);
				std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
				vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());
				int queueFamily = -1;
				for (uint32_t i = 0; i < queueFamilyCount; i++)
				{
					VkBool32 presentSupported = VK_FALSE;
					vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, i, ctx->surface, &presentSupported);
					if ((queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presentSupported)
					{
						queueFamily = (int) i;
						break;
					}
				}
				if (queueFamily < 0)
					continue;

				int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 :
					properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 1 : 0;
				if (score > bestScore)
				{
					bestScore = score;
					ctx->physicalDevice = physicalDevice;
					ctx->queueFamily = (uint32_t) queueFamily;
				}
			}
			if (ctx->physicalDevice == VK_NULL_HANDLE)
			{
				std::cout << "[Nvrhi] No GPU supports Vulkan 1.3 with dynamic rendering and presentation" << std::endl;
				return false;
			}
			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(ctx->physicalDevice, &properties);
			std::cout << "[Renderer] Renderer: " << properties.deviceName << std::endl;
			std::cout << "[Renderer] Vulkan version supported " << VK_API_VERSION_MAJOR(properties.apiVersion) << "." <<
				VK_API_VERSION_MINOR(properties.apiVersion) << "." << VK_API_VERSION_PATCH(properties.apiVersion) << std::endl;
			return true;
		}

		bool CreateDevice()
		{
			VkPhysicalDeviceVulkan13Features supported13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
			VkPhysicalDeviceFeatures2 supported = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
			supported.pNext = &supported13;
			vkGetPhysicalDeviceFeatures2(ctx->physicalDevice, &supported);

			VkPhysicalDeviceVulkan13Features features13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
			features13.dynamicRendering = VK_TRUE;
			features13.synchronization2 = VK_TRUE;
			features13.maintenance4 = supported13.maintenance4;
			VkPhysicalDeviceVulkan12Features features12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
			features12.timelineSemaphore = VK_TRUE;
			features12.pNext = &features13;
			VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
			features.features.fillModeNonSolid = supported.features.fillModeNonSolid;
			features.features.tessellationShader = supported.features.tessellationShader;
			features.features.samplerAnisotropy = supported.features.samplerAnisotropy;
			/* rg16f and rg32f storage images, used by the BRDF lookup table */
			features.features.shaderStorageImageExtendedFormats = supported.features.shaderStorageImageExtendedFormats;
			features.pNext = &features12;

			ctx->deviceExtensions = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

			/* Optional, materials with mesh shaders fail to compile without it */
			uint32_t extensionCount = 0;
			vkEnumerateDeviceExtensionProperties(ctx->physicalDevice, nullptr, &extensionCount, nullptr);
			std::vector<VkExtensionProperties> extensions(extensionCount);
			vkEnumerateDeviceExtensionProperties(ctx->physicalDevice, nullptr, &extensionCount, extensions.data());
			bool meshShaderExtension = false;
			for (const VkExtensionProperties& extension : extensions)
				meshShaderExtension = meshShaderExtension || strcmp(extension.extensionName, VK_EXT_MESH_SHADER_EXTENSION_NAME) == 0;
			VkPhysicalDeviceMeshShaderFeaturesEXT meshShaderFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
			if (meshShaderExtension)
			{
				VkPhysicalDeviceMeshShaderFeaturesEXT supportedMeshShader = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
				VkPhysicalDeviceFeatures2 supportedFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
				supportedFeatures.pNext = &supportedMeshShader;
				vkGetPhysicalDeviceFeatures2(ctx->physicalDevice, &supportedFeatures);
				if (supportedMeshShader.meshShader)
				{
					meshShaderFeatures.meshShader = VK_TRUE;
					meshShaderFeatures.taskShader = supportedMeshShader.taskShader;
					features13.pNext = &meshShaderFeatures;
					ctx->deviceExtensions.push_back(VK_EXT_MESH_SHADER_EXTENSION_NAME);
				}
			}

			float queuePriority = 1.0f;
			VkDeviceQueueCreateInfo queueInfo = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
			queueInfo.queueFamilyIndex = ctx->queueFamily;
			queueInfo.queueCount = 1;
			queueInfo.pQueuePriorities = &queuePriority;

			VkDeviceCreateInfo createInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
			createInfo.pNext = &features;
			createInfo.queueCreateInfoCount = 1;
			createInfo.pQueueCreateInfos = &queueInfo;
			createInfo.enabledExtensionCount = (uint32_t) ctx->deviceExtensions.size();
			createInfo.ppEnabledExtensionNames = ctx->deviceExtensions.data();
			if (vkCreateDevice(ctx->physicalDevice, &createInfo, nullptr, &ctx->device) != VK_SUCCESS)
			{
				std::cout << "[Nvrhi] Failed to create Vulkan device" << std::endl;
				return false;
			}
			vkGetDeviceQueue(ctx->device, ctx->queueFamily, 0, &ctx->queue);
			VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Device(ctx->device));

			nvrhi::vulkan::DeviceDesc deviceDesc;
			deviceDesc.errorCB = &ctx->messageCallback;
			deviceDesc.instance = ctx->instance;
			deviceDesc.physicalDevice = ctx->physicalDevice;
			deviceDesc.device = ctx->device;
			deviceDesc.graphicsQueue = ctx->queue;
			deviceDesc.graphicsQueueIndex = (int) ctx->queueFamily;
			deviceDesc.instanceExtensions = ctx->instanceExtensions.data();
			deviceDesc.numInstanceExtensions = ctx->instanceExtensions.size();
			deviceDesc.deviceExtensions = ctx->deviceExtensions.data();
			deviceDesc.numDeviceExtensions = ctx->deviceExtensions.size();
			ctx->nvrhiDevice = nvrhi::vulkan::createDevice(deviceDesc);
			if (!ctx->nvrhiDevice)
				return false;
			ctx->vulkanDevice = static_cast<nvrhi::vulkan::IDevice*>(ctx->nvrhiDevice.Get());
#ifdef SF_DEBUG
			ctx->nvrhiDevice = nvrhi::validation::createValidationLayer(ctx->nvrhiDevice);
#endif
			ctx->commandList = ctx->nvrhiDevice->createCommandList();
			return true;
		}

		void DestroySwapchain()
		{
			if (ctx->swapchain == VK_NULL_HANDLE)
				return;
			ctx->nvrhiDevice->waitForIdle();
			ctx->swapchainFramebuffers.clear();
			ctx->swapchainTextures.clear();
			ctx->nvrhiDevice->runGarbageCollection();
			for (VkSemaphore semaphore : ctx->acquireSemaphores)
				vkDestroySemaphore(ctx->device, semaphore, nullptr);
			for (VkSemaphore semaphore : ctx->presentSemaphores)
				vkDestroySemaphore(ctx->device, semaphore, nullptr);
			ctx->acquireSemaphores.clear();
			ctx->presentSemaphores.clear();
			vkDestroySwapchainKHR(ctx->device, ctx->swapchain, nullptr);
			ctx->swapchain = VK_NULL_HANDLE;
		}

		bool CreateSwapchain()
		{
			DestroySwapchain();

			VkSurfaceCapabilitiesKHR capabilities;
			vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx->physicalDevice, ctx->surface, &capabilities);
			glm::uvec2 size = ctx->window->GetSize();
			if (capabilities.currentExtent.width != UINT32_MAX)
				size = glm::uvec2(capabilities.currentExtent.width, capabilities.currentExtent.height);
			size = glm::clamp(size,
				glm::uvec2(capabilities.minImageExtent.width, capabilities.minImageExtent.height),
				glm::uvec2(capabilities.maxImageExtent.width, capabilities.maxImageExtent.height));
			if (size.x == 0 || size.y == 0)
				return false;

			uint32_t formatCount = 0;
			vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->physicalDevice, ctx->surface, &formatCount, nullptr);
			std::vector<VkSurfaceFormatKHR> formats(formatCount);
			vkGetPhysicalDeviceSurfaceFormatsKHR(ctx->physicalDevice, ctx->surface, &formatCount, formats.data());
			/* Shaders write gamma corrected values like with the default OpenGL framebuffer, so the swapchain is UNORM */
			VkSurfaceFormatKHR surfaceFormat = { VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
			for (const VkSurfaceFormatKHR& format : formats)
			{
				if (format.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
					continue;
				if (format.format == VK_FORMAT_B8G8R8A8_UNORM || format.format == VK_FORMAT_R8G8B8A8_UNORM)
				{
					surfaceFormat = format;
					break;
				}
			}
			if (surfaceFormat.format == VK_FORMAT_UNDEFINED)
			{
				std::cout << "[Nvrhi] The window surface does not support an 8 bit UNORM format" << std::endl;
				return false;
			}
			ctx->swapchainFormat = surfaceFormat.format == VK_FORMAT_B8G8R8A8_UNORM ? nvrhi::Format::BGRA8_UNORM : nvrhi::Format::RGBA8_UNORM;

			ctx->swapchainVsync = ctx->window->GetVsyncEnabled();
			uint32_t presentModeCount = 0;
			vkGetPhysicalDeviceSurfacePresentModesKHR(ctx->physicalDevice, ctx->surface, &presentModeCount, nullptr);
			std::vector<VkPresentModeKHR> presentModes(presentModeCount);
			vkGetPhysicalDeviceSurfacePresentModesKHR(ctx->physicalDevice, ctx->surface, &presentModeCount, presentModes.data());
			VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
			if (!ctx->swapchainVsync)
			{
				for (VkPresentModeKHR mode : presentModes)
				{
					if (mode == VK_PRESENT_MODE_MAILBOX_KHR)
						presentMode = mode;
					else if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR && presentMode != VK_PRESENT_MODE_MAILBOX_KHR)
						presentMode = mode;
				}
			}

			uint32_t imageCount = capabilities.minImageCount + 1;
			if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
				imageCount = capabilities.maxImageCount;

			VkSwapchainCreateInfoKHR createInfo = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
			createInfo.surface = ctx->surface;
			createInfo.minImageCount = imageCount;
			createInfo.imageFormat = surfaceFormat.format;
			createInfo.imageColorSpace = surfaceFormat.colorSpace;
			createInfo.imageExtent = { size.x, size.y };
			createInfo.imageArrayLayers = 1;
			createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
			createInfo.preTransform = capabilities.currentTransform;
			createInfo.compositeAlpha = (capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ?
				VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
			createInfo.presentMode = presentMode;
			createInfo.clipped = VK_TRUE;
			if (vkCreateSwapchainKHR(ctx->device, &createInfo, nullptr, &ctx->swapchain) != VK_SUCCESS)
			{
				std::cout << "[Nvrhi] Failed to create swapchain" << std::endl;
				return false;
			}
			ctx->swapchainSize = size;
			ctx->swapchainOutdated = false;

			vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &imageCount, nullptr);
			std::vector<VkImage> images(imageCount);
			vkGetSwapchainImagesKHR(ctx->device, ctx->swapchain, &imageCount, images.data());
			for (uint32_t i = 0; i < imageCount; i++)
			{
				nvrhi::TextureDesc textureDesc;
				textureDesc.setWidth(size.x)
					.setHeight(size.y)
					.setFormat(ctx->swapchainFormat)
					.setIsRenderTarget(true)
					.setInitialState(nvrhi::ResourceStates::Present)
					.setKeepInitialState(true)
					.setDebugName("Swapchain image");
				ctx->swapchainTextures.push_back(ctx->nvrhiDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image, nvrhi::Object(images[i]), textureDesc));
				ctx->swapchainFramebuffers.push_back(ctx->nvrhiDevice->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(ctx->swapchainTextures.back())));
			}

			VkSemaphoreCreateInfo semaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
			ctx->acquireSemaphores.resize(imageCount + 1);
			ctx->presentSemaphores.resize(imageCount);
			for (VkSemaphore& semaphore : ctx->acquireSemaphores)
				vkCreateSemaphore(ctx->device, &semaphoreInfo, nullptr, &semaphore);
			for (VkSemaphore& semaphore : ctx->presentSemaphores)
				vkCreateSemaphore(ctx->device, &semaphoreInfo, nullptr, &semaphore);
			ctx->acquireSemaphoreIndex = 0;
			return true;
		}

		void CreateSurfaceTextures(Surface& surface, uint32_t surfaceId, const glm::uvec2& size)
		{
			nvrhi::IDevice* device = ctx->nvrhiDevice;
			surface.size = size;
			nvrhi::Format colorFormat = surfaceId == WindowSurfaceId ? ctx->swapchainFormat : OffscreenColorFormat;

			nvrhi::TextureDesc colorDesc;
			colorDesc.setWidth(size.x)
				.setHeight(size.y)
				.setFormat(colorFormat)
				.setSampleCount(surface.sampleCount)
				.setDimension(surface.sampleCount > 1 ? nvrhi::TextureDimension::Texture2DMS : nvrhi::TextureDimension::Texture2D)
				.setIsRenderTarget(true)
				.setInitialState(nvrhi::ResourceStates::RenderTarget)
				.setKeepInitialState(true)
				.setDebugName("Surface color");
			surface.color = device->createTexture(colorDesc);

			surface.resolved = nullptr;
			if (surfaceId != WindowSurfaceId && surface.sampleCount > 1)
			{
				nvrhi::TextureDesc resolvedDesc;
				resolvedDesc.setWidth(size.x)
					.setHeight(size.y)
					.setFormat(colorFormat)
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("Surface resolved color");
				surface.resolved = device->createTexture(resolvedDesc);
			}

			nvrhi::FramebufferDesc framebufferDesc;
			framebufferDesc.addColorAttachment(surface.color);
			surface.depth = nullptr;
			if (surface.hasDepth)
			{
				nvrhi::TextureDesc depthDesc;
				depthDesc.setWidth(size.x)
					.setHeight(size.y)
					.setFormat(DepthFormat)
					.setSampleCount(surface.sampleCount)
				.setDimension(surface.sampleCount > 1 ? nvrhi::TextureDimension::Texture2DMS : nvrhi::TextureDimension::Texture2D)
					.setIsRenderTarget(true)
					.setInitialState(nvrhi::ResourceStates::DepthWrite)
					.setKeepInitialState(true)
					.setDebugName("Surface depth");
				surface.depth = device->createTexture(depthDesc);
				framebufferDesc.setDepthAttachment(surface.depth);
			}
			surface.framebuffer = device->createFramebuffer(framebufferDesc);
		}
	}
}

bool sf::Renderer::Nvrhi::Initialize(const Window& window, uint32_t windowSampleCount)
{
	assert(ctx == nullptr);
	ctx = new Context();
	ctx->window = &window;
	ctx->windowSampleCount = windowSampleCount > 0 ? windowSampleCount : 1;

	if (!CreateInstance() || !PickPhysicalDevice() || !CreateDevice())
		return false;
	CreateSwapchain(); // can fail while minimized, retried every frame

	Surface windowSurface;
	windowSurface.sampleCount = ctx->windowSampleCount;
	windowSurface.hasDepth = window.GetFramebufferToDraw().hasDepth;
	ctx->surfaces[WindowSurfaceId] = windowSurface;
	return true;
}

void sf::Renderer::Nvrhi::Terminate()
{
	if (ctx == nullptr)
		return;
	if (ctx->nvrhiDevice)
		ctx->nvrhiDevice->waitForIdle();
	ctx->surfaces.clear();
	ctx->framesInFlight.clear();
	ctx->queryPool.clear();
	ctx->commandList = nullptr;
	if (ctx->nvrhiDevice)
		DestroySwapchain();
	ctx->nvrhiDevice = nullptr;
	ctx->vulkanDevice = nullptr;
	if (ctx->device != VK_NULL_HANDLE)
		vkDestroyDevice(ctx->device, nullptr);
	if (ctx->surface != VK_NULL_HANDLE)
		vkDestroySurfaceKHR(ctx->instance, ctx->surface, nullptr);
	if (ctx->instance != VK_NULL_HANDLE)
		vkDestroyInstance(ctx->instance, nullptr);
	delete ctx;
	ctx = nullptr;
}

bool sf::Renderer::Nvrhi::BeginFrame()
{
	assert(!ctx->frameActive);
	glm::uvec2 windowSize = ctx->window->GetSize();
	if (windowSize.x == 0 || windowSize.y == 0)
		return false;
	if (ctx->swapchain == VK_NULL_HANDLE || ctx->swapchainOutdated ||
		windowSize != ctx->swapchainSize || ctx->window->GetVsyncEnabled() != ctx->swapchainVsync)
	{
		if (!CreateSwapchain())
			return false;
	}

	while (ctx->framesInFlight.size() >= MAX_FRAMES_IN_FLIGHT)
	{
		nvrhi::EventQueryHandle query = ctx->framesInFlight.front();
		ctx->framesInFlight.pop_front();
		ctx->nvrhiDevice->waitEventQuery(query);
		ctx->queryPool.push_back(query);
	}

	VkSemaphore acquireSemaphore = ctx->acquireSemaphores[ctx->acquireSemaphoreIndex];
	VkResult result = vkAcquireNextImageKHR(ctx->device, ctx->swapchain, UINT64_MAX, acquireSemaphore, VK_NULL_HANDLE, &ctx->swapchainIndex);
	if (result == VK_ERROR_OUT_OF_DATE_KHR)
	{
		ctx->swapchainOutdated = true;
		return false;
	}
	if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
	{
		std::cout << "[Nvrhi] Failed to acquire swapchain image" << std::endl;
		return false;
	}
	if (result == VK_SUBOPTIMAL_KHR)
		ctx->swapchainOutdated = true;
	ctx->acquireSemaphoreIndex = (ctx->acquireSemaphoreIndex + 1) % (uint32_t) ctx->acquireSemaphores.size();

	ctx->vulkanDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, acquireSemaphore, 0);
	ctx->commandList->open();
	ctx->frameActive = true;
	ctx->frameIndex++;
	return true;
}

void sf::Renderer::Nvrhi::EndFrame()
{
	if (!ctx->frameActive)
		return;
	ctx->frameActive = false;

	ctx->commandList->close();
	/* The acquire wait and this signal are attached to the next submission */
	ctx->vulkanDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, ctx->presentSemaphores[ctx->swapchainIndex], 0);
	ctx->nvrhiDevice->executeCommandList(ctx->commandList);

	VkPresentInfoKHR presentInfo = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = &ctx->presentSemaphores[ctx->swapchainIndex];
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = &ctx->swapchain;
	presentInfo.pImageIndices = &ctx->swapchainIndex;
	VkResult result = vkQueuePresentKHR(ctx->queue, &presentInfo);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
		ctx->swapchainOutdated = true;

	nvrhi::EventQueryHandle query;
	if (ctx->queryPool.empty())
		query = ctx->nvrhiDevice->createEventQuery();
	else
	{
		query = ctx->queryPool.back();
		ctx->queryPool.pop_back();
	}
	ctx->nvrhiDevice->resetEventQuery(query);
	ctx->nvrhiDevice->setEventQuery(query, nvrhi::CommandQueue::Graphics);
	ctx->framesInFlight.push_back(query);

	ctx->nvrhiDevice->runGarbageCollection();
}

void sf::Renderer::Nvrhi::BeginOffscreenWork()
{
	assert(!ctx->frameActive && !ctx->offscreenWorkActive);
	ctx->commandList->open();
	ctx->offscreenWorkActive = true;
	/* Volatile buffers are written again like in a new frame */
	ctx->frameIndex++;
}

void sf::Renderer::Nvrhi::EndOffscreenWork()
{
	assert(ctx->offscreenWorkActive);
	ctx->offscreenWorkActive = false;
	ctx->commandList->close();
	ctx->nvrhiDevice->executeCommandList(ctx->commandList);
	ctx->nvrhiDevice->waitForIdle();
	ctx->nvrhiDevice->runGarbageCollection();
}

void sf::Renderer::Nvrhi::SubmitAndWait()
{
	assert(ctx->frameActive || ctx->offscreenWorkActive);
	ctx->commandList->close();
	/* During a frame this is the submission that waits for the swapchain image, EndFrame's still signals the present */
	ctx->nvrhiDevice->executeCommandList(ctx->commandList);
	ctx->nvrhiDevice->waitForIdle();
	ctx->commandList->open();
	/* Volatile buffers are written again in the reopened command list */
	ctx->frameIndex++;
}

bool sf::Renderer::Nvrhi::IsFrameActive()
{
	return ctx != nullptr && ctx->frameActive;
}

uint64_t sf::Renderer::Nvrhi::GetFrameIndex()
{
	return ctx->frameIndex;
}

nvrhi::IDevice* sf::Renderer::Nvrhi::GetDevice()
{
	return ctx->nvrhiDevice;
}

nvrhi::ICommandList* sf::Renderer::Nvrhi::GetCommandList()
{
	assert(ctx->frameActive || ctx->offscreenWorkActive);
	return ctx->commandList;
}

uint32_t sf::Renderer::Nvrhi::CreateSurface(uint32_t sampleCount, bool hasDepth)
{
	uint32_t surfaceId = ctx->nextSurfaceId++;
	Surface& surface = ctx->surfaces[surfaceId];
	surface.sampleCount = sampleCount > 0 ? sampleCount : 1;
	surface.hasDepth = hasDepth;
	return surfaceId;
}

void sf::Renderer::Nvrhi::DestroySurface(uint32_t surfaceId)
{
	assert(surfaceId != WindowSurfaceId);
	if (ctx != nullptr)
		ctx->surfaces.erase(surfaceId);
}

sf::Renderer::Nvrhi::Surface* sf::Renderer::Nvrhi::GetSurface(uint32_t surfaceId, const glm::uvec2& size)
{
	std::unordered_map<uint32_t, Surface>::iterator it = ctx->surfaces.find(surfaceId);
	assert(it != ctx->surfaces.end());
	Surface& surface = it->second;
	/* The window surface is resolved into the swapchain so they have to match */
	glm::uvec2 targetSize = surfaceId == WindowSurfaceId ? ctx->swapchainSize : size;
	if (targetSize.x == 0 || targetSize.y == 0)
		return nullptr;
	if (surface.size != targetSize || !surface.framebuffer)
		CreateSurfaceTextures(surface, surfaceId, targetSize);
	return &surface;
}

void sf::Renderer::Nvrhi::ResolveSurface(uint32_t surfaceId)
{
	Surface& surface = ctx->surfaces[surfaceId];
	if (!surface.color)
		return;
	nvrhi::ITexture* destination = surfaceId == WindowSurfaceId ? ctx->swapchainTextures[ctx->swapchainIndex].Get() : surface.resolved.Get();
	if (destination == nullptr)
		return; // single sampled display panels are displayed directly
	if (surfaceId == WindowSurfaceId && surface.size != ctx->swapchainSize)
		return;
	if (surface.sampleCount > 1)
		ctx->commandList->resolveTexture(destination, nvrhi::AllSubresources, surface.color, nvrhi::AllSubresources);
	else
		ctx->commandList->copyTexture(destination, nvrhi::TextureSlice(), surface.color, nvrhi::TextureSlice());
}

nvrhi::ITexture* sf::Renderer::Nvrhi::GetSurfaceDisplayTexture(uint32_t surfaceId)
{
	std::unordered_map<uint32_t, Surface>::iterator it = ctx->surfaces.find(surfaceId);
	if (it == ctx->surfaces.end())
		return nullptr;
	return it->second.resolved ? it->second.resolved.Get() : it->second.color.Get();
}

nvrhi::IFramebuffer* sf::Renderer::Nvrhi::GetSwapchainFramebuffer()
{
	assert(ctx->frameActive);
	return ctx->swapchainFramebuffers[ctx->swapchainIndex];
}
