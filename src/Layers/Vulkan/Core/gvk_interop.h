// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// For the vendors' SDKs, which speak Vulkan themselves: the device's own handles (as pointers, the words of Vulkan's headers
// stay with who includes them), its queues, and the place in the immediate context where an SDK records.
#pragma once

#include "gvk.h"

#include <functional>
#include <vector>

namespace gvk::impl
{
// What an SDK sharing the device (NVIDIA Streamline) needs the instance and the device to have. Features are
// member names of VkPhysicalDeviceVulkan12Features / VkPhysicalDeviceVulkan13Features; what the device lacks is
// left out with a log line.
struct ExternalRequirements
{
    std::vector<const char*> instanceExtensions, deviceExtensions, features12, features13;
    u32 graphicsQueues = 0, computeQueues = 0; // extra queues the SDK records on
    // Queues of the first optical flow family (VK_NV_optical_flow), which the layer itself never uses: the SDK's
    // motion estimation records there natively. Left out where the device has no such family or feature.
    u32 opticalFlowQueues = 0;
    // The layer drives NVIDIA's low latency mode itself (SetLatencyMode): no SDK here does.
    bool lowLatency = false;
};

// The native objects of the device, for an SDK that records on them (Vulkan handles as pointers).
struct NativeDeviceInfo
{
    void* instance = nullptr;       // VkInstance
    void* physicalDevice = nullptr; // VkPhysicalDevice
    void* device = nullptr;         // VkDevice
    // The first of the extra queues made for the SDK (past the layer's own in the same family).
    u32 graphicsFamily = 0, graphicsQueueIndex = 0;
    u32 computeFamily = 0, computeQueueIndex = 0;
    // The queues kept for an SDK's presenter (DeviceCreateInfo::presentQueues), past the SDK's.
    u32 presentFamily = 0, presentQueueIndex = 0, presentQueueCount = 0;
    // The optical flow queues the SDK asked for, from index 0 of their family (0 queues: there are none).
    u32 opticalFlowFamily = 0, opticalFlowQueueCount = 0;
};

// An SDK that was not ready when the device was made (Streamline starts beside it): between two swap chains, with the
// device idle, `handOver` gives it what DeviceCreateInfo::deviceCreated said, then its entry points take the driver's
// place as DeviceCreateInfo::deviceProc does. No buffer of the chain may be held.
void AdoptSdk(gvk::SwapChain* chain, void (*handOver)(), void* (*deviceProc)(const char* name));

// Waits for everything on the device, queues an SDK submits to from threads of its own among them. For an SDK that
// was told to stop: one that still waits for the game's next frame would never let it return.
void WaitForEveryQueue(gvk::Device* device);

// The queue an SDK hands its submissions to from any thread (VkSubmitInfo array, VkFence): under the lock the
// layer submits with. Returns a VkResult.
enum class Queue : u32
{
    Graphics,
    Compute, // the graphics queue where the device has no async compute queue
};
int SubmitToQueue(gvk::Device* device, Queue queue, u32 count, const void* submits, void* fence);

// The VkQueue behind Queue (the layer's own; null for another device).
void* NativeQueue(gvk::Device* device, Queue queue);

// The waits an SDK makes itself, for the Vulkan names "vkDeviceWaitIdle" and "vkQueueWaitIdle", to hand it in place of
// the loader's (null for another name or a device that is not this library's). Each queue the layer submits to gets
// an empty batch with a fence under the queue's lock, and the fences are waited for with no lock held: such a wait
// may last until the game goes on (an SDK's presenter waits for the game's next frame), so the game must be free to.
// The SDK's own queues are its to keep still, and the loading screen's queue never holds anything of an SDK's.
void* SdkWaitFunction(gvk::Device* device, const char* name);

// The process's presents and swap chains made, read or destroyed go one at a time, for the Vulkan names
// "vkQueuePresentKHR", "vkCreateSwapchainKHR", "vkGetSwapchainImagesKHR" and "vkDestroySwapchainKHR" handed to an SDK
// that presents from a thread of its own (null for another name or a device that is not this library's). An overlay
// that hooks them (RivaTuner Statistics Server) keeps state of its own across every chain of the process and crashed
// the driver when two threads presented at once. The renderer's own calls go through the same gate. It is the innermost
// lock: nothing but the call itself is waited for under it. A call that waits for it longer than kSwapChainGateLimitMs goes
// on without it, once said in the log: a holder stuck in the driver must not stop the game as well.
inline constexpr u32 kSwapChainGateLimitMs = 3000;
void* SwapChainGateFunction(gvk::Device* device, const char* name);

// The device's native objects (queue indices 0: the layer's own queues) and the vkGetDeviceProcAddr it
// resolved its calls through. False for another device.
bool GetNativeDevice(gvk::Device* device, NativeDeviceInfo& out, void** getDeviceProcAddr);

// A texture as an SDK takes it: Vulkan handles as pointers, the rest as their Vulkan values.
struct NativeImage
{
    void* image = nullptr;  // VkImage
    void* memory = nullptr; // VkDeviceMemory
    void* view = nullptr;   // VkImageView of mip 0, layer 0 (the depth aspect of a depth texture)
    u32 layout = 0;        // VkImageLayout it is in for the SDK's access
    u32 format = 0;        // VkFormat
    u32 width = 0, height = 0, mipLevels = 0, arrayLayers = 0;
    u32 createFlags = 0;   // VkImageCreateFlags
    u32 usage = 0;         // VkImageUsageFlags
};

// Puts a texture of the immediate context into the layout of a compute access (`write`: GENERAL storage,
// else SHADER_READ_ONLY_OPTIMAL) and describes it. Call before BeginNative.
bool PrepareNativeImage(gvk::Context* context, gvk::Resource* resource, bool write, NativeImage& out);

// The immediate context's command buffer (VkCommandBuffer) with no rendering open and every pending barrier
// recorded; null on another device or a lost one.
void* BeginNative(gvk::Context* context);

// After the SDK recorded: the layer binds its own state again for the next draw or dispatch.
void EndNative(gvk::Context* context);

// Runs `work` where the immediate context's commands are recorded, in their order: on the recording thread when
// the engine writes ahead (the call returns at once), else here. The context `work` gets is the one the three
// calls above take there without waiting for the stream; what `work` refers to has to live until it ran (a
// waiting Flush is past it). False: no such context, `work` is dropped.
bool RunNative(gvk::Context* immediate, std::function<void(gvk::Context*)> work);
} // namespace gvk::impl

namespace gvk
{
using impl::ExternalRequirements;
using impl::NativeDeviceInfo;
using impl::AdoptSdk;
using impl::WaitForEveryQueue;
using impl::Queue;
using impl::SubmitToQueue;
using impl::SdkWaitFunction;
using impl::SwapChainGateFunction;
using impl::kSwapChainGateLimitMs;
using impl::NativeQueue;
using impl::GetNativeDevice;
using impl::NativeImage;
using impl::PrepareNativeImage;
using impl::BeginNative;
using impl::EndNative;
using impl::RunNative;
} // namespace gvk
