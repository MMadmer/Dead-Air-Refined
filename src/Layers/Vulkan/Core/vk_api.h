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
#include "gvk_system.h"

#include "Layers/Vulkan/Platform/Surface.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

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

// ---- a swap chain an SDK makes (AMD FSR and NVIDIA DLSS frame generation) ---------------------------

// Takes the place of the VkSwapchainKHR calls (handles and structures as pointers). The layer keeps the surface,
// the back buffer and the copy into the acquired image; the provider creates the chain, lists its images,
// acquires and presents. Only one chain of a provider exists at a time: the old one goes before the new one is
// made. Present is called without the layer's queue lock (SubmitToQueue takes it), unless the provider asks for it.
class SwapChainProvider
{
public:
    virtual ~SwapChainProvider() = default;
    // vkCreateSwapchainKHR: `createInfo` a VkSwapchainCreateInfoKHR without extensions, `swapchain` a
    // VkSwapchainKHR* to fill. Returns a VkResult.
    virtual int Create(const void* createInfo, void* swapchain) = 0;
    // `last`: no chain is made through this provider after it (another provider, the layer's own, the end). Null for a
    // provider whose chain went before that was known. What the provider does with the presented frames on queues of
    // its own is over when it returns: the semaphores of the presents go next.
    virtual void Destroy(void* swapchain, bool last) = 0;
    virtual int GetImages(void* swapchain, u32* count, void* images) = 0;
    virtual int Acquire(void* swapchain, u64 timeout, void* semaphore, u32* index) = 0;
    virtual int Present(void* queue, const void* presentInfo) = 0;
    // The provider's own passes read the presented image: it is handed over in SHADER_READ_ONLY_OPTIMAL instead of
    // PRESENT_SRC_KHR.
    virtual bool ReadsPresentedImage() const { return false; }
    // The provider submits to the presenting queue inside Present, on the calling thread: Present is called under the
    // layer's queue lock, and nothing it waits for may need that lock.
    virtual bool PresentsUnderQueueLock() const { return false; }
    // False: the provider paces its own presents and takes no vsync mode. A vsync'd chain is then made with the mode
    // that shows the newest frame without tearing.
    virtual bool TakesVsync() const { return true; }
};

// Makes the chain again, now, through `provider` (null: the layer's own). No buffer of the chain may be held.
// False for a chain that is not this library's or a chain that could not be made (it is then the layer's own).
bool SetSwapChainProvider(gvk::SwapChain* chain, SwapChainProvider* provider);
// Takes the chain down for good, through its provider while that is still there. Only its last Release may follow.
void EndSwapChain(gvk::SwapChain* chain);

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

// Adaptive vsync (rs_vsync): the vsync'd presents of a swap chain of this library go out FIFO_RELAXED, which
// tears a frame that missed its refresh; a change recreates the chain at the next present. False when the
// surface has no such mode (or the chain is not this library's): the caller tears late frames itself.
bool SetAdaptiveVsync(gvk::SwapChain* chain, bool adaptive);

// The id the next present of a swap chain of this library carries (VkPresentIdKHR), when it is above the last one:
// an SDK that pairs its latency markers with the presents (Streamline's Reflex on VK_NV_low_latency2) names the frame.
void SetNextPresentId(gvk::SwapChain* chain, u64 id);

// Submits and presents from a thread of its own, in call order. On by default; a chain provider (frame generation)
// keeps everything on the calling thread.
void SetSubmitThread(gvk::Device* device, bool enabled);

// Called around the next real present of `chain` on the thread that performs it: `end` false, then true.
using PresentMarker = void (*)(void* token, bool end);
void SetPresentMarker(gvk::SwapChain* chain, PresentMarker marker, void* token);

// The refresh rate of the display that shows the chain, in hertz, 0 when nobody knows it: what the vsync'd presents are
// paced by (present_pacing.h). Told whenever the window's display or its mode changes.
void SetRefreshRate(gvk::SwapChain* chain, float hertz);

// The colours of a chain follow the format of its back buffer: R10G10B10A2_UNORM is HDR10 (BT.2020, the PQ curve),
// R16G16B16A16_FLOAT is scRGB (linear BT.709, 1.0 = 80 nits), any other is sRGB. False once the last driver chain could
// not be made for them, the display having left its HDR mode: it shows sRGB then, and the caller resizes the buffers to a
// format of 8 bits.
bool CarriesOutput(gvk::SwapChain* chain);

// How many driver chains were made behind `chain`: a setting the driver keeps per chain is given again when it moved.
u32 SwapChainGeneration(gvk::SwapChain* chain);

// AMD Anti-Lag (VK_AMD_anti_lag, NativeCaps::antiLag). Input: right before the input of `frame` is read, the driver
// holds the caller there until the graphics card is about to run out of work. Present: right before that frame's real
// present, on the thread that performs it. Released: the driver's own setting decides again.
enum class AntiLagStage : u32
{
    Input,
    Present,
    Released,
};
void AntiLagUpdate(gvk::Device* device, AntiLagStage stage, u64 frame);

// NVIDIA Reflex without an SDK (VK_NV_low_latency2, NativeCaps::lowLatency). The mode belongs to the driver's chain and is
// given again when SwapChainGeneration moved; on a provider's chain nothing happens. A frame is named by the id its present
// carries (SetNextPresentId). LatencySleep holds the caller, right before the input of a frame is read, until the graphics
// card is about to run out of work; with the mode off it returns at once.
enum class LatencyMarker : u32
{
    SimulationStart,
    SimulationEnd,
    RenderSubmitStart,
    RenderSubmitEnd,
    PresentStart,
    PresentEnd,
};
void SetLatencyMode(gvk::SwapChain* chain, bool on, bool boost);
void LatencySleep(gvk::SwapChain* chain);
void MarkLatency(gvk::SwapChain* chain, LatencyMarker marker, u64 frame);

// Whether the adapter can run the Vulkan renderer: a Vulkan 1.3 device with the features the layer needs.
// Creates and destroys a throw-away instance and device; `reason` gets a short text when it cannot.
bool ProbeAdapter(const AdapterId& adapter, char* reason, size_t reasonSize);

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

// True for objects created by this library.
bool IsLayerDevice(gvk::Device* device);

// Saves the pipeline cache now (it is also saved when the device is destroyed).
void SavePipelineCache(gvk::Device* device);

// Builds in the background the graphics pipelines the journal of earlier sessions and the release's journal
// (`shipped`: shaders_cache_pack/r6/pipelines.journal, may be null) know whose shaders exist now. Returns at once.
void PrewarmPipelines(gvk::Device* device, const void* shipped, size_t shippedSize);

// ---- capabilities -----------------------------------------------------------------------------

struct NativeCaps
{
    u32 apiVersion = 0;              // VK_MAKE_API_VERSION of the device
    u32 driverVersion = 0;
    u32 vendorId = 0;                // PCI vendor (0x10DE NVIDIA, 0x1002 AMD, 0x8086 Intel)
    u32 deviceId = 0;
    char deviceName[256]{};
    char driverName[256]{};
    char driverInfo[256]{};
    bool asyncCompute = false;        // a compute-only queue family is used
    bool transferQueue = false;       // a transfer-only queue family carries creation-time uploads
    bool rebar = false;               // dynamic data lives in CPU-visible video memory
    u64 rebarBytes = 0;            // size of the DEVICE_LOCAL | HOST_VISIBLE heap
    bool dynamicState3 = false;       // blend enable/equation/write mask, polygon mode, sample mask dynamic
    bool vertexInputDynamic = false;  // input layouts out of the pipeline key
    bool pipelineLibrary = false;     // VK_EXT_graphics_pipeline_library with fast linking
    bool multiDraw = false;           // VK_EXT_multi_draw
    bool pushDescriptors = false;     // VK_KHR_push_descriptor
    bool nullDescriptors = false;     // VK_EXT_robustness2 nullDescriptor
    bool shadingRate = false;         // VK_KHR_fragment_shading_rate: pipeline and attachment rates
    u32 shadingRateTexel = 0;        // attachment texel size (8 or 16)
    bool shadingRateLarge = false;    // 4x4 fragments (the additional rates)
    bool rayQuery = false;            // VK_KHR_ray_query + acceleration structures
    bool bindless = false;            // the bindless arrays below, in compute and pixel shaders
    bool presentWait = false;         // VK_KHR_present_wait
    bool antiLag = false;             // VK_AMD_anti_lag
    bool lowLatency = false;          // VK_NV_low_latency2, when ExternalRequirements::lowLatency asked for it
    bool memoryBudget = false;        // VK_EXT_memory_budget
    bool fragmentShaderInterlock = false; // rasterizer ordered views
    bool float16 = false, int16 = false, int64Atomics = false;
    u32 subgroupSize = 0;            // the default wave size of compute
    u32 subgroupSizeMin = 0, subgroupSizeMax = 0; // VK_EXT_subgroup_size_control range (Intel 8..32, AMD 32..64)
    bool subgroupArithmetic = false;  // wave reductions and prefix ops in every stage the engine uses
    float timestampPeriod = 0.f;      // nanoseconds per timestamp tick
};

// The device's capabilities, masked by DeviceCreateInfo::disabledFeatures. Null for other devices.
const NativeCaps* GetNativeCaps(gvk::Device* device);

// ---- Extensions of the base interfaces ---------------------------------------------------------------

// vkCmdDraw*IndirectCount over Direct3D 11-created argument buffers with a GPU count (null = maxCount records).
void DrawIndexedIndirectCount(gvk::Context* context, gvk::Buffer* args, u32 offset, u32 maxCount,
    gvk::Buffer* count, u32 countOffset);
void DrawInstancedIndirectCount(gvk::Context* context, gvk::Buffer* args, u32 offset, u32 maxCount,
    gvk::Buffer* count, u32 countOffset);

// Indexed draws that share every binding, in their order, as one call where the device has VK_EXT_multi_draw. A shader
// counts them by DrawIndex + BaseInstance.
constexpr u32 kMaxDrawRanges = 1024; // of a call: what every device takes
void DrawIndexedRanges(gvk::Context* context, const DrawRange* ranges, u32 count);

// Blocks until the GPU passed the End of `query` (recorded on `context`), at most `timeoutMs`: the engine's CPU/GPU
// throttle sleeps in the driver instead of polling GetData. False on a timeout or a query that has not ended.
bool WaitQuery(gvk::Context* context, gvk::Asynchronous* query, u32 timeoutMs);
// How much longer than the thread that presents the recording thread was at a frame, up to the frame's last submission:
// the newest frame both are done with, in nanoseconds. For the thread that presents.
u64 FrameTail(gvk::Device* device);

// Local video memory of the adapter (VK_EXT_memory_budget; the heap sizes without it).
bool QueryVideoMemory(gvk::Device* device, u64& budget, u64& usage);
// The calling thread's images go to blocks of their own (1): the chains the texture stream loads and lets go of, whose
// holes would otherwise stay in the blocks of the level's long-lived resources (da_texture_stream.cpp); a move (2) takes
// only the room those blocks have. 0: off.
void StreamedAllocations(u32 mode);
u32 StreamedAllocationsMode();
// The stream's blocks are emptied one at a time, and the empty block goes back to the driver. StreamedEvacuation: the
// block being emptied, nothing new placed in it, once per scan (0: none). StreamedEvacuationCandidate: the emptiest
// block worth emptying while the blocks hold `minSlack` bytes of holes (0: none). StartStreamedEvacuation: the candidate
// is emptied when `sizes` - its chains, all it holds - fit the other blocks' holes.
u64 StreamedEvacuation(gvk::Device* device);
u64 StreamedEvacuationCandidate(gvk::Device* device, u64 minSlack);
bool StartStreamedEvacuation(gvk::Device* device, u64 block, const u64* sizes, u32 count);
// The block a resource's memory lies in (0: memory of its own, or none).
u64 ResourceBlock(gvk::Resource* resource);
// Writes into the log what holds the video memory: the budget, the process's use, the allocator's blocks and every
// resource with memory of its own by kind, by folder or name and the largest ones; the memory targets share by turns.
void LogMemoryCensus(gvk::Device* device);
// The video memory a resource lies in (0 for none), its share of a TransientHeap too.
u64 ResourceBytes(gvk::Resource* resource);

// Memory that textures share by turns: the targets of a frame, each needed by a few passes only. Which texture lies where
// is the caller's plan: two that hold their contents at the same time never lie over one another. A texture takes its
// memory by being used while it does not hold it - in the order of the commands, wherever they are recorded - and begins
// undefined: its first use is a clear or a write of every pixel that is read later. From then to the first use of another
// one over it, it is a texture like any other; before and after that a shader reads zeros from it. A texture read after
// it lost its memory in the same frame is named in the log once.
// The plan counts by the passes of the frame, up to 32 of them: SetFramePass says which one the commands that follow on the
// immediate context belong to, and `passes` of a texture has a bit for each that the plan lets it be used in. A use in
// another pass, where the plan may have given its memory away, is named in the log once.
class TransientHeap;
struct TransientNeeds
{
    u64 size = 0, alignment = 1;
    u32 typeBits = 0;  // the kinds of memory it can lie in: textures of one heap have a kind in common
    bool alone = false; // it takes no memory but its own
};
bool QueryTransientNeeds(gvk::Device* device, const gvk::Texture2DDesc& desc, TransientNeeds& needs);
TransientHeap* CreateTransientHeap(gvk::Device* device, u64 size, u32 typeBits);
void ReleaseTransientHeap(TransientHeap* heap); // the memory stays until its last texture is gone and the card is done
gvk::Result CreateTransientTexture(TransientHeap* heap, u64 offset, u32 passes, const gvk::Texture2DDesc& desc,
    gvk::Texture2D** texture);
// `name` lives as long as the program. Null: no pass, the time between two frames.
void SetFramePass(gvk::Context* context, u32 pass, const char* name);
// The figures of all heaps kept for a crash report: NoteVideoMemory reads them (at most once a second; the swap chain's
// present calls it), NotedVideoMemory hands the last ones over - local budget and usage, non-local budget and usage -
// with no lock and no Vulkan call, false before the first reading or for another adapter's ids (0: any).
void NoteVideoMemory(gvk::Device* device);
bool NotedVideoMemory(u32 vendorId, u32 deviceId, u64 figures[4]);

// The persistently mapped bytes of a STAGING buffer with CPU_ACCESS_WRITE (an upload ring the caller fills
// without Map): writes are not synchronized, the caller never touches bytes the GPU may still copy from.
void* PersistentData(gvk::Buffer* buffer);

// ---- ray tracing: the renderer's RT lane (da_rt_*.cpp, docs/dead-air/VULKAN_RENDERER.md) --------------------
// The lane's compute shaders bind like any other through the Direct3D 11 calls, plus what Direct3D 11 has no word for: the
// bindless arrays in descriptor set kBindlessSet ([[vk::binding(0, 7)]] 2D textures, [[vk::binding(1, 7)]] raw
// buffers, one index space for both), a push-constant block of at most kRtPushConstantBytes and the scene as an SRV
// of an acceleration structure. Everything here needs GetNativeCaps()->rayQuery - but the bindless arrays, which pixel
// shaders read too, and RequireRead: GetNativeCaps()->bindless; the push constants, the sections, a buffer's address and
// the upload memory need nothing.

constexpr u32 kBindlessSet = 7;
constexpr u32 kBindlessInvalid = ~0u;
constexpr u32 kRtPushConstantBytes = 64;

// The device's bindless range: contiguous; kBindlessInvalid when full. Thread-safe. A slot the GPU
// may read this frame is never rewritten: allocate a new one and free the old.
u32 AllocateBindless(gvk::Device* device, u32 count);
void WriteBindless(gvk::Device* device, u32 index, gvk::ShaderResourceView* view); // a 2D texture; null = none
void WriteBindlessBuffer(gvk::Device* device, u32 index, gvk::Buffer* buffer);     // its bytes as a raw buffer
void FreeBindless(gvk::Device* device, u32 index, u32 count); // reusable after the frames in flight

// The push constants of the following dispatches (context state, up to kRtPushConstantBytes).
void SetComputePushConstants(gvk::Context* context, const void* data, u32 size);

// Keeps the compute shader, the first `srvs` shader resources, the first `uavs` unordered access views, constant
// buffer 0 and samplers 0-3 of `context`; RestoreComputeSection binds them again.
// Sections nest. Neither call waits for the recording thread.
void SaveComputeSection(gvk::Context* context, u32 srvs, u32 uavs);
void RestoreComputeSection(gvk::Context* context);

// A device-local buffer of the lane: device address, build input, 256-byte aligned, readable and writable by
// shaders through its address or a bindless slot; `data` fills it before the next submission (null: zeros).
gvk::Result CreateRtBuffer(gvk::Device* device, u64 size, const void* data, const char* name, gvk::Buffer** out);
// Writes a part of a buffer created without data, before its first use: a large one is made and filled piece by piece,
// so its bytes never stand in memory all at once. Any thread; offsets and sizes are multiples of four.
void FillNewBuffer(gvk::Buffer* buffer, u64 offset, const void* data, u64 size);
// Calls `action(object)` once no command written so far can still read or write what `object` stands for: the recording
// thread has passed it and the device has completed it. Any thread may ask; the call comes on a thread of the layer's
// choosing and must neither wait nor draw.
void AfterUse(gvk::Device* device, void* object, void (*action)(void*));
// The device address of a buffer's bytes; 0 for dynamic buffers (their bytes move).
u64 BufferAddress(gvk::Buffer* buffer);
// Upload memory of the context's frame with its device address (shader reads, build inputs), valid until the
// frame's work completed.
struct UploadSpan
{
    void* cpu = nullptr;
    u64 address = 0;
};
UploadSpan AllocateUpload(gvk::Context* context, u64 size, u64 alignment);
// Textures (and GPU-written buffers) into the state compute and pixel shaders read them in, for reads the layer cannot
// see (bindless slots). Outside a pass.
void RequireRead(gvk::Context* context, gvk::Resource* const* resources, u32 count);
// Grows whenever texture contents may have changed outside render targets (copies, updates, mips) and when
// textures are created or destroyed: bindless tables built from textures are refreshed when it moved.
u64 TextureWriteGeneration(gvk::Device* device);

// Acceleration structures (VK_KHR_acceleration_structure), each in a buffer of its own.
struct AccelTriangles
{
    u64 vertexAddress = 0; // float3 positions, or four snorm16 (xyz used)
    u32 vertexStride = 0, vertexCount = 0;
    u64 indexAddress = 0;
    u32 indexCount = 0;
    bool index32 = false; // 32-bit indices, else 16-bit ones
    bool opaque = true;       // false: any-hit candidates reach the shader's query loop, each once
    bool snorm16 = false;
};
// The build flags, with Vulkan's values.
enum AccelFlags : u32
{
    AccelAllowUpdate = 0x1,
    AccelCompaction = 0x2,
    AccelFastTrace = 0x4,
    AccelFastBuild = 0x8,
};
struct AccelSizes
{
    u64 result = 0, build = 0, update = 0;
};
// A bottom level over `count` meshes, or (geometry null) a top level of `count` instances.
bool AccelBuildSizes(gvk::Device* device, const AccelTriangles* geometry, u32 count, u32 flags, AccelSizes& out);
class Accel;
Accel* CreateAccel(gvk::Device* device, bool top, u64 size, const char* name);
void ReleaseAccel(Accel* accel); // once the GPU finished the work recorded so far
u64 AccelAddress(const Accel* accel);
// The scene as a pass binds it (an SRV slot). The view holds the structure's storage, not the structure: release the
// view before the structure.
gvk::Result CreateAccelView(Accel* accel, gvk::ShaderResourceView** view);
// Records one build on the immediate context (no rendering open); nothing orders it after earlier work or before
// later work but AccelBarrier. `instances`: VkAccelerationStructureInstanceKHR records (gvk::RaytracingInstanceDesc's
// layout), 16-byte aligned.
struct AccelBuild
{
    Accel* dst = nullptr;
    Accel* src = nullptr; // the structure an update refits (`update`)
    const AccelTriangles* geometry = nullptr;
    u32 count = 0;       // meshes, or instances of a top level
    u64 instances = 0;
    u32 flags = 0;
    bool update = false;
    u64 scratch = 0;   // aligned to 256
};
void BuildAccel(gvk::Context* context, const AccelBuild& build);
// Every build in one command: none of them may read what another writes (their scratch ranges apart).
void BuildAccels(gvk::Context* context, const AccelBuild* builds, u32 count);
void CopyAccelCompact(gvk::Context* context, Accel* dst, Accel* src);
// Every write so far (shaders, copies, builds) before every access that follows, builds included.
void AccelBarrier(gvk::Context* context);
// Compacted sizes of built structures (AccelCompaction), recorded after an AccelBarrier and read once the work
// completed (Flush with wait).
class AccelSizeQuery;
AccelSizeQuery* CreateAccelSizeQuery(gvk::Device* device, u32 count);
void WriteCompactedSizes(gvk::Context* context, AccelSizeQuery* query, Accel* const* accels, u32 first, u32 count);
bool ReadCompactedSizes(AccelSizeQuery* query, u64* sizes, u32 count);
void ReleaseAccelSizeQuery(AccelSizeQuery* query);

// ---- native work of an SDK on the immediate context (DLSS, FSR) ------------------------------------------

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

// ---- submission ---------------------------------------------------------------------------------

// Submits the immediate context's recorded work; with `wait` also waits until the GPU is idle.
void Flush(gvk::Context* immediate, bool wait);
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
using impl::ExternalRequirements;
using impl::NativeDeviceInfo;
using impl::DeviceCreateInfo;
using impl::CreateDevice;
using impl::CreateSwapChainForWindow;
using impl::SwapChainProvider;
using impl::SetSwapChainProvider;
using impl::EndSwapChain;
using impl::AdoptSdk;
using impl::WaitForEveryQueue;
using impl::Queue;
using impl::SubmitToQueue;
using impl::SdkWaitFunction;
using impl::SwapChainGateFunction;
using impl::kSwapChainGateLimitMs;
using impl::LockPumping;
using impl::NativeQueue;
using impl::SetAdaptiveVsync;
using impl::SetNextPresentId;
using impl::SetSubmitThread;
using impl::PresentMarker;
using impl::SetPresentMarker;
using impl::SetRefreshRate;
using impl::CarriesOutput;
using impl::SwapChainGeneration;
using impl::AntiLagStage;
using impl::AntiLagUpdate;
using impl::LatencyMarker;
using impl::SetLatencyMode;
using impl::LatencySleep;
using impl::MarkLatency;
using impl::ProbeAdapter;
using impl::IsLayerDevice;
using impl::SavePipelineCache;
using impl::PrewarmPipelines;
using impl::NativeCaps;
using impl::GetNativeCaps;
using impl::DrawIndexedIndirectCount;
using impl::DrawInstancedIndirectCount;
using impl::kMaxDrawRanges;
using impl::DrawIndexedRanges;
using impl::WaitQuery;
using impl::FrameTail;
using impl::QueryVideoMemory;
using impl::StreamedAllocations;
using impl::StreamedAllocationsMode;
using impl::StreamedEvacuation;
using impl::StreamedEvacuationCandidate;
using impl::TransientHeap;
using impl::TransientNeeds;
using impl::QueryTransientNeeds;
using impl::CreateTransientHeap;
using impl::ReleaseTransientHeap;
using impl::CreateTransientTexture;
using impl::SetFramePass;
using impl::StartStreamedEvacuation;
using impl::ResourceBlock;
using impl::LogMemoryCensus;
using impl::ResourceBytes;
using impl::NoteVideoMemory;
using impl::NotedVideoMemory;
using impl::PersistentData;
using impl::kBindlessSet;
using impl::kBindlessInvalid;
using impl::kRtPushConstantBytes;
using impl::AllocateBindless;
using impl::WriteBindless;
using impl::WriteBindlessBuffer;
using impl::FreeBindless;
using impl::SetComputePushConstants;
using impl::SaveComputeSection;
using impl::RestoreComputeSection;
using impl::CreateRtBuffer;
using impl::FillNewBuffer;
using impl::AfterUse;
using impl::BufferAddress;
using impl::UploadSpan;
using impl::AllocateUpload;
using impl::RequireRead;
using impl::TextureWriteGeneration;
using impl::AccelTriangles;
using impl::AccelFlags;
using impl::AccelAllowUpdate;
using impl::AccelCompaction;
using impl::AccelFastTrace;
using impl::AccelFastBuild;
using impl::AccelSizes;
using impl::AccelBuildSizes;
using impl::Accel;
using impl::CreateAccel;
using impl::ReleaseAccel;
using impl::AccelAddress;
using impl::CreateAccelView;
using impl::AccelBuild;
using impl::BuildAccel;
using impl::BuildAccels;
using impl::CopyAccelCompact;
using impl::AccelBarrier;
using impl::AccelSizeQuery;
using impl::CreateAccelSizeQuery;
using impl::WriteCompactedSizes;
using impl::ReadCompactedSizes;
using impl::ReleaseAccelSizeQuery;
using impl::GetNativeDevice;
using impl::NativeImage;
using impl::PrepareNativeImage;
using impl::BeginNative;
using impl::EndNative;
using impl::RunNative;
using impl::Flush;
} // namespace gvk
