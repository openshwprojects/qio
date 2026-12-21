/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// vk_loader.cpp - Dynamic Vulkan 1.0 runtime loader (vulkan-1.dll / libvulkan.so.1 / libvulkan.1.dylib)
#include "vk_loader.h"
#include <string.h>

#ifndef _WIN32
#include <dlfcn.h>
#endif

vkDispatch_s vkd;

#ifdef _WIN32
static HMODULE g_vkLib = 0;
#else
static void *g_vkLib = 0;
#endif

bool VK_LoadLibrary() {
	if (g_vkLib && vkd.GetInstanceProcAddr && vkd.CreateInstance) {
		return false;
	}
	memset(&vkd, 0, sizeof(vkd));

#ifdef _WIN32
	g_vkLib = LoadLibraryA("vulkan-1.dll");
	if (g_vkLib == 0) {
		return true;
	}
	vkd.GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)GetProcAddress(g_vkLib, "vkGetInstanceProcAddr");
#elif defined(__APPLE__)
	g_vkLib = dlopen("libvulkan.1.dylib", RTLD_NOW | RTLD_LOCAL);
	if (g_vkLib == 0) {
		g_vkLib = dlopen("libMoltenVK.dylib", RTLD_NOW | RTLD_LOCAL);
	}
	if (g_vkLib == 0) {
		return true;
	}
	vkd.GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(g_vkLib, "vkGetInstanceProcAddr");
#else
	g_vkLib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if (g_vkLib == 0) {
		g_vkLib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
	}
	if (g_vkLib == 0) {
		return true;
	}
	vkd.GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(g_vkLib, "vkGetInstanceProcAddr");
#endif

	if (vkd.GetInstanceProcAddr == 0) {
		VK_UnloadLibrary();
		return true;
	}
	vkd.CreateInstance = (PFN_vkCreateInstance)vkd.GetInstanceProcAddr(0, "vkCreateInstance");
	if (vkd.CreateInstance == 0) {
		VK_UnloadLibrary();
		return true;
	}
	return false;
}

#define VK_LOAD_INST(fn) \
	vkd.fn = (PFN_vk##fn)vkd.GetInstanceProcAddr(instance, "vk" #fn); \
	if (vkd.fn == 0) return true;

bool VK_LoadInstanceFunctions(VkInstance instance) {
	if (instance == 0 || vkd.GetInstanceProcAddr == 0) {
		return true;
	}
	VK_LOAD_INST(GetDeviceProcAddr);
	VK_LOAD_INST(DestroyInstance);
	VK_LOAD_INST(EnumeratePhysicalDevices);
	VK_LOAD_INST(GetPhysicalDeviceProperties);
	VK_LOAD_INST(GetPhysicalDeviceFeatures);
	VK_LOAD_INST(GetPhysicalDeviceFormatProperties);
	VK_LOAD_INST(GetPhysicalDeviceQueueFamilyProperties);
	VK_LOAD_INST(GetPhysicalDeviceMemoryProperties);
	VK_LOAD_INST(CreateDevice);
	VK_LOAD_INST(DestroyDevice);
#ifdef _WIN32
	VK_LOAD_INST(CreateWin32SurfaceKHR);
#endif
	VK_LOAD_INST(DestroySurfaceKHR);
	VK_LOAD_INST(GetPhysicalDeviceSurfaceSupportKHR);
	VK_LOAD_INST(GetPhysicalDeviceSurfaceCapabilitiesKHR);
	VK_LOAD_INST(GetPhysicalDeviceSurfaceFormatsKHR);
	VK_LOAD_INST(GetPhysicalDeviceSurfacePresentModesKHR);
	return false;
}

#define VK_LOAD_DEV(fn) \
	vkd.fn = (PFN_vk##fn)vkd.GetDeviceProcAddr(device, "vk" #fn); \
	if (vkd.fn == 0) return true;

bool VK_LoadDeviceFunctions(VkDevice device) {
	if (device == 0 || vkd.GetDeviceProcAddr == 0) {
		return true;
	}
	VK_LOAD_DEV(GetDeviceQueue);
	VK_LOAD_DEV(QueueSubmit);
	VK_LOAD_DEV(QueueWaitIdle);
	VK_LOAD_DEV(DeviceWaitIdle);

	VK_LOAD_DEV(AllocateMemory);
	VK_LOAD_DEV(FreeMemory);
	VK_LOAD_DEV(MapMemory);
	VK_LOAD_DEV(UnmapMemory);

	VK_LOAD_DEV(CreateBuffer);
	VK_LOAD_DEV(DestroyBuffer);
	VK_LOAD_DEV(GetBufferMemoryRequirements);
	VK_LOAD_DEV(BindBufferMemory);

	VK_LOAD_DEV(CreateImage);
	VK_LOAD_DEV(DestroyImage);
	VK_LOAD_DEV(GetImageMemoryRequirements);
	VK_LOAD_DEV(BindImageMemory);
	VK_LOAD_DEV(CreateImageView);
	VK_LOAD_DEV(DestroyImageView);

	VK_LOAD_DEV(CreateShaderModule);
	VK_LOAD_DEV(DestroyShaderModule);
	VK_LOAD_DEV(CreatePipelineLayout);
	VK_LOAD_DEV(DestroyPipelineLayout);
	VK_LOAD_DEV(CreateGraphicsPipelines);
	VK_LOAD_DEV(DestroyPipeline);

	VK_LOAD_DEV(CreateSampler);
	VK_LOAD_DEV(DestroySampler);
	VK_LOAD_DEV(CreateDescriptorSetLayout);
	VK_LOAD_DEV(DestroyDescriptorSetLayout);
	VK_LOAD_DEV(CreateDescriptorPool);
	VK_LOAD_DEV(DestroyDescriptorPool);
	VK_LOAD_DEV(ResetDescriptorPool);
	VK_LOAD_DEV(AllocateDescriptorSets);
	VK_LOAD_DEV(UpdateDescriptorSets);

	VK_LOAD_DEV(CreateRenderPass);
	VK_LOAD_DEV(DestroyRenderPass);
	VK_LOAD_DEV(CreateFramebuffer);
	VK_LOAD_DEV(DestroyFramebuffer);

	VK_LOAD_DEV(CreateCommandPool);
	VK_LOAD_DEV(DestroyCommandPool);
	VK_LOAD_DEV(AllocateCommandBuffers);
	VK_LOAD_DEV(FreeCommandBuffers);
	VK_LOAD_DEV(ResetCommandBuffer);
	VK_LOAD_DEV(BeginCommandBuffer);
	VK_LOAD_DEV(EndCommandBuffer);

	VK_LOAD_DEV(CreateSemaphore);
	VK_LOAD_DEV(DestroySemaphore);
	VK_LOAD_DEV(CreateFence);
	VK_LOAD_DEV(DestroyFence);
	VK_LOAD_DEV(WaitForFences);
	VK_LOAD_DEV(ResetFences);

	VK_LOAD_DEV(CreateQueryPool);
	VK_LOAD_DEV(DestroyQueryPool);
	VK_LOAD_DEV(GetQueryPoolResults);

	VK_LOAD_DEV(CreateSwapchainKHR);
	VK_LOAD_DEV(DestroySwapchainKHR);
	VK_LOAD_DEV(GetSwapchainImagesKHR);
	VK_LOAD_DEV(AcquireNextImageKHR);
	VK_LOAD_DEV(QueuePresentKHR);

	VK_LOAD_DEV(CmdBeginRenderPass);
	VK_LOAD_DEV(CmdEndRenderPass);
	VK_LOAD_DEV(CmdBindPipeline);
	VK_LOAD_DEV(CmdSetViewport);
	VK_LOAD_DEV(CmdSetScissor);
	VK_LOAD_DEV(CmdSetDepthBias);
	VK_LOAD_DEV(CmdBindDescriptorSets);
	VK_LOAD_DEV(CmdBindVertexBuffers);
	VK_LOAD_DEV(CmdBindIndexBuffer);
	VK_LOAD_DEV(CmdDraw);
	VK_LOAD_DEV(CmdDrawIndexed);
	VK_LOAD_DEV(CmdCopyBufferToImage);
	VK_LOAD_DEV(CmdCopyImageToBuffer);
	VK_LOAD_DEV(CmdPipelineBarrier);
	VK_LOAD_DEV(CmdClearAttachments);
	VK_LOAD_DEV(CmdResetQueryPool);
	VK_LOAD_DEV(CmdBeginQuery);
	VK_LOAD_DEV(CmdEndQuery);
	return false;
}

void VK_UnloadLibrary() {
	memset(&vkd, 0, sizeof(vkd));
	if (g_vkLib) {
#ifdef _WIN32
		FreeLibrary(g_vkLib);
#else
		dlclose(g_vkLib);
#endif
		g_vkLib = 0;
	}
}
