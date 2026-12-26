// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// xrVulkan: a native Vulkan backend behind the object interfaces of gvk.h the renderer is written against
// (docs/dead-air/VULKAN_RENDERER.md). Every command becomes
// Vulkan work - pipelines with the state the
// device lets be dynamic, descriptor sets written per stage, batched synchronization2 barriers, dynamic
// rendering begun lazily with clears folded into load operations, and real parallel command buffers for
// the deferred contexts. Shaders are SPIR-V compiled by DXC from the same HLSL.
//
// The library depends on the Windows headers, the Vulkan headers and the C++ standard library only.
#pragma once

#include "gvk.h"
#include "gvk_interop.h"
#include "gvk_system.h"

#include "Layers/Vulkan/Platform/Surface.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>

namespace gvk::impl
{
// ---- creation ---------------------------------------------------------------------------------

using LogSink = void (*)(const char* line);

// What holds the calling thread up, for whoever keeps an account of it: a pipeline being made, by its shaders' names, or,
// without a name, a wait for the card or for the layer's own thread. Both calls get the same place to keep something in.
struct HoldUps
{
    static constexpr size_t kPlace = 64;
    void (*begin)(void* place, const char* pipeline) = nullptr;
    void (*end)(void* place, const char* pipeline) = nullptr;
};

// The work of the layer's own threads, for whoever draws a line of time: `end` is called where `begin` said yes. A name
// lives as long as the program.
struct Zones
{
    bool (*begin)(const char* name) = nullptr;
    void (*end)() = nullptr;
};

// Capabilities a run switches off (DeviceCreateInfo::disabledFeatures); every fallback can then be
// tested on hardware that has everything.
enum NativeFeature : u32
{
    NativeFeatureAsyncCompute = 1u << 0,   // -vk_no_async: one queue for everything
    NativeFeatureTransferQueue = 1u << 1,  // -vk_no_transfer: creation-time uploads on the graphics queue
    NativeFeatureDynamicState3 = 1u << 2,  // -vk_no_eds3: blend and polygon state in the pipeline key
    NativeFeatureVertexInput = 1u << 3,    // -vk_no_vertex_input: input layouts in the pipeline key
    NativeFeatureRebar = 1u << 4,          // -vk_no_rebar: dynamic data in system memory
    NativeFeatureShadingRate = 1u << 5,    // -vk_no_vrs
    NativeFeaturePipelineLibrary = 1u << 6, // -vk_no_gpl: whole pipelines only
    NativeFeatureMultiDraw = 1u << 7,      // -vk_no_multidraw
    NativeFeatureDepth24 = 1u << 8,        // -vk_no_d24: D32S8 for every D24S8 depth
    NativeFeatureRayQuery = 1u << 9,       // -vk_no_rt: no ray queries, no ray traced effects
    NativeFeatureMarks = 1u << 10,         // -vk_no_marks: the card marks no passes for the account of a hang
};

struct DeviceCreateInfo
{
    AdapterId adapter{};            // the one the engine selected (gvk::Adapters); none = the first discrete GPU
    bool validation = false;        // -vkdebug: VK_LAYER_KHRONOS_validation, messages go to the log
    bool syncValidation = false;    // -vksync: synchronization validation as well (slow)
    bool stats = false;             // -vkstats: the layer's per-frame work counters in the log
    bool strictVsync = false;       // -vsync_strict: a vsync'd present always waits for the previous one (present_pacing.h)
    bool labels = false;            // debug labels for capture tools (RenderDoc, Nsight); implied by validation
    std::filesystem::path pipelineCachePath; // file of the persistent pipeline cache, may be empty
    LogSink log = nullptr;          // receives complete lines, no trailing newline
    HoldUps holdUps;
    Zones zones;
    u32 disabledFeatures = 0;      // NativeFeature bits
    // The immediate context records on a thread of its own: the caller's calls become commands of a stream
    // (vk_stream.h) and the caller goes on at once. Off: the caller's thread records (-vk_no_rthread).
    bool recordingThread = true;
    // An SDK sharing the device: asked for its requirements before the instance exists, told when it does, given the
    // native objects right after the device exists (null = none).
    void (*externalRequirements)(ExternalRequirements& out) = nullptr;
    void (*instanceCreated)() = nullptr;
    void (*deviceCreated)(const NativeDeviceInfo& device) = nullptr;
    // The SDK's own entry points the layer calls instead of the driver's (by name, asked after deviceCreated):
    // the swap chain calls, so it sees every present, and image creation, so it knows the images it is
    // handed. Null result = the driver's.
    void* (*deviceProc)(const char* name) = nullptr;
    // Queues nobody else submits to, for a presenter thread (AMD FSR frame generation presents and acquires on its own
    // queues): of the graphics family, or of the compute family where the graphics one is too small (a Radeon has one
    // graphics queue). As many as the family has.
    u32 presentQueues = 0;
    // The loading screen's presenter shares the device (GetLoadingDevice): a graphics-family queue of its own past
    // the presenters' above, where the family has one.
    bool loadingQueue = false;
    // An SDK that asks more of the device once the physical device is chosen (Intel XeSS): its extensions, and - only
    // when the device has every one of them - the features it writes into the chain (VkPhysicalDeviceFeatures2,
    // structures added where the chain lacks them; the head it returns goes to vkCreateDevice, null = keep the
    // layer's). Right before vkCreateDevice; its names and structures outlive the calls.
    void (*deviceExtensions)(void* instance, void* physicalDevice, std::vector<const char*>& out) = nullptr;
    void* (*deviceFeatures)(void* instance, void* physicalDevice, void* features2) = nullptr;
};

// Creates the Vulkan device and returns it behind gvk::Device / gvk::Context (immediate). The
// reported feature level is 11_1.
gvk::Result CreateDevice(const DeviceCreateInfo& info, gvk::Device** device, gvk::Context** immediate,
    gvk::FeatureLevel* featureLevel);

// A swap chain of the window behind gvk::SwapChain. Any description is accepted; GetBuffer(0) always
// means "the current back buffer".
gvk::Result CreateSwapChainForWindow(gvk::Device* device, void* window, const gvk::SwapChainDesc1* desc,
    gvk::SwapChain** swapChain);

// Submits and presents from a thread of its own, in call order. On by default; a chain provider (frame generation)
// keeps everything on the calling thread.
void SetSubmitThread(gvk::Device* device, bool enabled);

// The device the loading screen's presenter (gvk_loading.cpp) draws its frames with: one device in the process. Its queue nobody else submits to, or the graphics
// queue under the queue's lock where the family had none to spare. From the creation of a device made with
// DeviceCreateInfo::loadingQueue until its shutdown; the engine stops the presenter first.
struct LoadingDeviceInfo
{
    void* instance = nullptr;       // VkInstance
    void* physicalDevice = nullptr; // VkPhysicalDevice
    void* device = nullptr;         // VkDevice
    void* queue = nullptr;          // VkQueue
    u32 family = 0;
    std::mutex* queueLock = nullptr; // null for a queue of its own
    std::recursive_mutex* quietLock = nullptr; // held around every use of the queue, before queueLock (LockPumping)
    std::atomic<int>* quietChanging = nullptr; // a swap chain's change under way: quietLock is not to be taken
    bool pushDescriptors = false;
};
bool GetLoadingDevice(LoadingDeviceInfo& out);

// Takes a lock without leaving the calling thread's windows unanswered: what another thread sends them meanwhile is
// handled, since the holder may be waiting for exactly that (a present or a swap chain's change reaches windows).
// With a time limit the lock may come back not held.
template <class Lock>
std::unique_lock<Lock> LockPumping(Lock& lock, u32 limitMs = ~0u)
{
    std::unique_lock held(lock, std::defer_lock);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(limitMs);
    while (!held.try_lock())
    {
        if (limitMs != ~0u && std::chrono::steady_clock::now() >= deadline)
            break;
        Platform::answer_windows();
    }
    return held;
}

// True for objects created by this library.
bool IsLayerDevice(gvk::Device* device);

// Saves the pipeline cache now (it is also saved when the device is destroyed).
void SavePipelineCache(gvk::Device* device);

// Builds in the background the graphics pipelines the journal of earlier sessions and the release's journal
// (`shipped`: shaders_cache_pack/r6/pipelines.journal, may be null) know whose shaders exist now. Returns at once.
void PrewarmPipelines(gvk::Device* device, const void* shipped, size_t shippedSize);

// Makes the pipeline of a compute shader, which its first dispatch would make otherwise. Any thread; blocks.
void MakePipeline(gvk::Device* device, gvk::ComputeShader* shader);
} // namespace gvk::impl

// The library's interface as the renderer names it; the implementation stays in gvk::impl.
namespace gvk
{
using impl::HoldUps;
using impl::LogSink;
using impl::NativeFeature;
using impl::NativeFeatureAsyncCompute;
using impl::NativeFeatureTransferQueue;
using impl::NativeFeatureDynamicState3;
using impl::NativeFeatureVertexInput;
using impl::NativeFeatureRebar;
using impl::NativeFeatureShadingRate;
using impl::NativeFeaturePipelineLibrary;
using impl::NativeFeatureMultiDraw;
using impl::NativeFeatureDepth24;
using impl::NativeFeatureRayQuery;
using impl::NativeFeatureMarks;
using impl::DeviceCreateInfo;
using impl::CreateDevice;
using impl::CreateSwapChainForWindow;
using impl::LockPumping;
using impl::SetSubmitThread;
using impl::IsLayerDevice;
using impl::SavePipelineCache;
using impl::PrewarmPipelines;
using impl::MakePipeline;
} // namespace gvk
