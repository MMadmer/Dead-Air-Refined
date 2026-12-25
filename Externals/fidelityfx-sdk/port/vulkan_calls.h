// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The functions of Vulkan the sources call by their names. The program links no library of Vulkan: they are pointers
// here, included before each of the sources (VK_NO_PROTOTYPES), and are given before anything of the SDK is called.
#pragma once

#include <vulkan/vulkan.h>

#define FFX_INSTANCE_CALLS(CALL) \
    CALL(vkEnumerateDeviceExtensionProperties) \
    CALL(vkGetPhysicalDeviceFeatures2) \
    CALL(vkGetPhysicalDeviceMemoryProperties) \
    CALL(vkGetPhysicalDeviceProperties) \
    CALL(vkGetPhysicalDeviceProperties2) \
    CALL(vkGetPhysicalDeviceQueueFamilyProperties) \
    CALL(vkGetPhysicalDeviceSurfaceSupportKHR)

#define FFX_DEVICE_CALLS(CALL) \
    CALL(vkAcquireNextImageKHR) \
    CALL(vkAllocateCommandBuffers) \
    CALL(vkAllocateDescriptorSets) \
    CALL(vkAllocateMemory) \
    CALL(vkBeginCommandBuffer) \
    CALL(vkBindBufferMemory) \
    CALL(vkBindImageMemory) \
    CALL(vkCmdBeginRenderPass) \
    CALL(vkCmdBindDescriptorSets) \
    CALL(vkCmdBindPipeline) \
    CALL(vkCmdCopyImage) \
    CALL(vkCmdDraw) \
    CALL(vkCmdEndRenderPass) \
    CALL(vkCmdPipelineBarrier) \
    CALL(vkCmdSetScissor) \
    CALL(vkCmdSetViewport) \
    CALL(vkCreateBuffer) \
    CALL(vkCreateCommandPool) \
    CALL(vkCreateDescriptorPool) \
    CALL(vkCreateDescriptorSetLayout) \
    CALL(vkCreateFramebuffer) \
    CALL(vkCreateGraphicsPipelines) \
    CALL(vkCreateImage) \
    CALL(vkCreateImageView) \
    CALL(vkCreatePipelineLayout) \
    CALL(vkCreateRenderPass) \
    CALL(vkCreateSemaphore) \
    CALL(vkCreateShaderModule) \
    CALL(vkCreateSwapchainKHR) \
    CALL(vkDestroyBuffer) \
    CALL(vkDestroyCommandPool) \
    CALL(vkDestroyDescriptorPool) \
    CALL(vkDestroyDescriptorSetLayout) \
    CALL(vkDestroyFramebuffer) \
    CALL(vkDestroyImage) \
    CALL(vkDestroyImageView) \
    CALL(vkDestroyPipeline) \
    CALL(vkDestroyPipelineLayout) \
    CALL(vkDestroyRenderPass) \
    CALL(vkDestroySemaphore) \
    CALL(vkDestroyShaderModule) \
    CALL(vkDestroySwapchainKHR) \
    CALL(vkDeviceWaitIdle) \
    CALL(vkEndCommandBuffer) \
    CALL(vkFreeCommandBuffers) \
    CALL(vkFreeDescriptorSets) \
    CALL(vkFreeMemory) \
    CALL(vkGetBufferMemoryRequirements) \
    CALL(vkGetDeviceProcAddr) \
    CALL(vkGetImageMemoryRequirements) \
    CALL(vkGetSemaphoreCounterValue) \
    CALL(vkGetSwapchainImagesKHR) \
    CALL(vkMapMemory) \
    CALL(vkQueuePresentKHR) \
    CALL(vkQueueSubmit) \
    CALL(vkQueueWaitIdle) \
    CALL(vkResetCommandBuffer) \
    CALL(vkResetCommandPool) \
    CALL(vkUpdateDescriptorSets) \
    CALL(vkWaitSemaphores)

#define FFX_DECLARE_CALL(name) extern __attribute__((visibility("hidden"))) PFN_##name name;
FFX_INSTANCE_CALLS(FFX_DECLARE_CALL)
FFX_DEVICE_CALLS(FFX_DECLARE_CALL)
#undef FFX_DECLARE_CALL
