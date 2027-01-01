// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Internal declarations of xrVulkan (see vk_api.h and docs/dead-air/VULKAN_RENDERER.md). The Direct3D 11 semantics
// (objects, binding state, hazards, dynamic buffer versions, deferred contexts) are the layer's contract; the
// backend is Vulkan 1.3: timeline semaphores, synchronization2, dynamic rendering, extended dynamic state.
//
// Ownership of the implementation files:
//   vk_loader.cpp          vulkan-1.dll and the function table
//   vk_infra.cpp           log, hashing, formats, memory, frame memory, deferred releaser, descriptor layouts
//                          and pools, null resources, pipeline cache, query pools
//   vk_spirv.cpp           a shader's interface from its container's reflection, stage linking, device abilities
//   vk_device.cpp          Device (gvk::Device), instance/device creation, frames, state object caches,
//                          input layouts, shaders, the creation part of vk_api.h
//   vk_objects.cpp         resources, views, queries, command lists
//   vk_transient.cpp       memory that several images share by turns
//   vk_context_state.cpp   Context: binding API, Get* API, hazards, draw/dispatch preparation, draws
//   vk_context_ops.cpp     Context: command buffers, barriers and layouts, rendering, Map/Unmap, copies,
//                          clears, resolves, queries, ClearState, Flush, command list execution
//   vk_swapchain.cpp       SwapChain (gvk::SwapChain) over VkSwapchainKHR, back buffer proxy, present
//   vk_diagnostics.cpp     a lost or hanging card: its passes, the driver's account, the buffers of an address
//   vk_native.cpp          capabilities and the Direct3D 11-path extensions (indirect count, shading rate)
#pragma once

#include "vk_api.h"
#include "gvk_bindless.h"
#include "gvk_caps.h"
#include "gvk_commands.h"
#include "gvk_memory.h"
#include "gvk_present.h"
#include "gvk_raytracing.h"
#include "vk_loader.h"
#include "gvk_shader.h"
#include "constant_sets.h"
#include "descriptor_sets.h"
#include "device_account.h"
#include "memory_ranges.h"
#include "present_pacing.h"
#include "submit_fifo.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <parallel_hashmap/phmap.h>

namespace gvk::impl
{
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i32 = std::int32_t;

class Device;
class Context;
class SwapChain;
class Resource;
class View;
class Shader;
class CommandStream;
class FrontContext;

// ============================================================================================
// Limits and constants
// ============================================================================================

// Frames the CPU may record ahead of the GPU before the memory of a frame is recycled.
constexpr u32 kFramesInFlight = 3;

constexpr u32 kMaxCBs = gvk::COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT; // 14
constexpr u32 kMaxSRVs = 32;      // Direct3D 11 allows 128; higher slots are refused with a log line
constexpr u32 kMaxSamplers = gvk::COMMONSHADER_SAMPLER_SLOT_COUNT; // 16
constexpr u32 kMaxUAVs = 8;
constexpr u32 kMaxRTVs = gvk::SIMULTANEOUS_RENDER_TARGET_COUNT; // 8
constexpr u32 kMaxVBs = 16;
constexpr u32 kMaxViewports = 16;
// The contexts a device has at most: what an object and a resource keep for each of them (Context::Mark).
constexpr u32 kMaxContexts = 16;

// SPIR-V bindings of the register classes as the compiler gives them (gvk_shader.h;
// docs/dead-air/vulkan-native/SHADERS.md section 2: class base plus register, all in set 0, which the layer moves to the
// stage's set at shader creation; the shared blocks of constant_sets.h have their index for a binding in the set of their
// own).
constexpr u32 kBindingCB = shader::kBindingCBuffer;
constexpr u32 kBindingSRV = shader::kBindingTexture;
constexpr u32 kBindingSampler = shader::kBindingSampler;
constexpr u32 kBindingUAV = shader::kBindingUav;
constexpr u32 kBindingCounter = shader::kBindingCounter;
constexpr u32 kBindingLimit = shader::kBindingLimit;
// The RT lane (vk_raytracing.cpp): compute layouts of shaders with bindless arrays carry the device's bindless set
// at this index (the shaders' kBindlessSet is moved here).
constexpr u32 kComputeBindlessSet = 1;
// Private MiscFlags of the lane's buffers (CreateRtBuffer, CreateAccel); no Direct3D 11 caller sets these bits.
constexpr u32 kMiscRtBuffer = 0x40000000u;     // device address, build input, storage, 256-byte aligned
constexpr u32 kMiscAccelStorage = 0x80000000u; // acceleration structure storage

// Descriptor sets of the graphics pipeline layouts: the one with the blocks all the stages share, which keeps what is
// bound to it from layout to layout, and one per stage in the order of gvk::Stage. Compute uses set 0.
constexpr u32 kStageCount = u32(Stage::Count);
constexpr u32 kGraphicsStages = 5;
constexpr u32 kSharedSet = 0;
constexpr u32 kFirstStageSet = 1;
// The device's bindless set in the layouts of pixel shaders that read it: after the stages' own.
constexpr u32 kGraphicsBindlessSet = kFirstStageSet + kGraphicsStages;
inline u32 SetOf(Stage stage) { return stage == Stage::CS ? 0u : kFirstStageSet + u32(stage); }
// The descriptors of one set at most: the registers of every class and room for resources without one.
constexpr u32 kMaxSetItems = 128;
VkShaderStageFlagBits VkStageOf(Stage stage);

// Memory pages.
constexpr u64 kEmergencyFrameBytes = 512ull << 20; // frame memory without a Present before a frame is forced
constexpr u64 kUploadBlockSize = 32ull << 20;    // the buffers frame memory lies in
constexpr u64 kUploadPieceSize = 512ull << 10;   // and what a context takes of them at a time, at least
constexpr u64 kDynamicPageSize = 8ull << 20;     // versions of dynamic buffers
constexpr u64 kInitUploadPageSize = 32ull << 20; // creation-time data
// Device memory blocks of the suballocator. The last block of each kind is partly empty and a level's textures leave holes
// as they come and go: at 256 MB blocks that was half a gigabyte of an 8 GB card that held nothing (the census, 1440p).
constexpr u64 kBlockSize = 64ull << 20;
constexpr u64 kSmallHeapBlockSize = 32ull << 20; // blocks on heaps under 4 GB (the 256 MB BAR)
constexpr u64 kDedicatedThreshold = 64ull << 20; // bigger images get their own allocation

// ============================================================================================
// Utilities (vk_infra.cpp)
// ============================================================================================

void SetLogSink(LogSink sink);
void SetHoldUps(const HoldUps& holdUps); // before any other thread runs
class HoldUp
{
public:
    explicit HoldUp(const char* pipeline = nullptr);
    ~HoldUp();
    HoldUp(const HoldUp&) = delete;
    HoldUp& operator=(const HoldUp&) = delete;

private:
    alignas(16) std::byte m_place[HoldUps::kPlace];
    const char* m_pipeline;
};
void SetZones(const Zones& zones); // before any other thread runs
class Zone
{
public:
    explicit Zone(const char* name);
    ~Zone();
    Zone(const Zone&) = delete;
    Zone& operator=(const Zone&) = delete;

private:
    const bool m_on;
};
void Log(const char* fmt, ...);
void LogOnce(const void* key, const char* fmt, ...);
u64 Hash64(const void* data, size_t size, u64 seed = 0);
inline u64 HashCombine(u64 a, u64 b) { return Hash64(&b, sizeof(b), a); }

// Formats.
struct FormatInfo
{
    VkFormat format = VK_FORMAT_UNDEFINED; // the Vulkan format of the gvk format (typeless: its UNORM/UINT member)
    VkImageAspectFlags aspect = 0;         // COLOR, DEPTH | STENCIL ...
    u32 blockBytes = 0;                    // bytes per texel (per 4x4 block for block-compressed formats)
    u32 blockWidth = 1;                    // 4 for block-compressed formats
    bool depth = false, stencil = false, typeless = false, srgb = false, compressed = false;
};
const FormatInfo& Format(gvk::Format format);
// The view format of `format` for a view's purpose (a depth texture read as R24X8 / X24G8 ...).
VkFormat ViewFormat(gvk::Format format, bool readStencil);
gvk::Format TypelessOf(gvk::Format format);
bool IsDepthFormat(gvk::Format format);
// Depth formats this device has (D24S8 is missing on AMD: D32S8 stands in).
void InitFormatSupport(VkPhysicalDevice physical, bool allowD24);

// ============================================================================================
// Synchronisation (vk_infra.cpp)
// ============================================================================================

// A timeline semaphore; values are handed out by Next() and signalled by the submissions that carry them.
// One step of the submit thread: a submission, then a present. Empty parts are skipped.
struct SubmitJob
{
    bool submit = false;
    std::vector<VkCommandBufferSubmitInfo> buffers;
    VkSemaphoreSubmitInfo waits[3]{};
    u32 waitCount = 0;
    VkSemaphoreSubmitInfo signals[2]{};
    u32 signalCount = 0;
    u64 value = 0;

    SwapChain* present = nullptr;
    VkSemaphore done = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    u32 image = 0;
    u64 presentId = 0;
    bool usePresentId = false;
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    bool useMode = false;
    PresentMarker marker = nullptr;
    void* markerToken = nullptr;

    void Clear()
    {
        submit = false;
        buffers.clear();
        waitCount = signalCount = 0;
        present = nullptr;
        marker = nullptr;
        markerToken = nullptr;
    }
};
using SubmitFifo = xrsubmit::Fifo<SubmitJob>;

class Timeline
{
public:
    bool Init(VkDevice device);
    void Shutdown(VkDevice device);
    VkSemaphore Handle() const { return m_semaphore; }
    // The value the next submission signals (resources released now are safe after it).
    u64 NextValue() const { return m_next.load(std::memory_order_acquire); }
    // Takes the next value for a submission.
    u64 Take() { return m_next.fetch_add(1, std::memory_order_acq_rel); }
    u64 Completed(VkDevice device);
    bool IsComplete(VkDevice device, u64 value) { return value <= Completed(device); }
    // VK_SUCCESS once the GPU passed `value`, VK_TIMEOUT after `timeoutNs`, else the error of the wait.
    VkResult Wait(VkDevice device, u64 value, u64 timeoutNs);

private:
    VkSemaphore m_semaphore = VK_NULL_HANDLE;
    std::atomic<u64> m_next{1};
    std::atomic<u64> m_completed{0};
};

// Objects released by the engine while the GPU may still use them live until the timeline passes.
class DeferredReleaser
{
public:
    void Init(Device* device, Timeline* timeline) { m_device = device; m_timeline = timeline; }
    void Defer(std::function<void()>&& action); // runs after the current NextValue()
    void Collect(bool all);                     // runs what the timeline allows (all: everything)

private:
    struct Entry
    {
        u64 value;
        std::function<void()> action;
    };
    Device* m_device = nullptr;
    Timeline* m_timeline = nullptr;
    std::mutex m_lock;
    std::vector<Entry> m_entries;
};

// ============================================================================================
// Memory (vk_infra.cpp)
// ============================================================================================

enum class MemoryClass : u8
{
    Device,   // DEVICE_LOCAL: textures, render targets, static buffers
    Upload,   // HOST_VISIBLE | HOST_COHERENT, video memory where the BAR allows: rings, dynamic data
    Staging,  // HOST_VISIBLE | HOST_COHERENT in system memory: creation-time data
    Readback, // HOST_VISIBLE | HOST_CACHED: staging reads, query results
    Count
};

struct Allocation
{
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
    u8* cpu = nullptr;    // persistently mapped (host-visible classes)
    u32 type = ~0u;       // memory type index
    u32 block = ~0u;      // ~0u = dedicated
    u32 range = ~0u;      // its place in the block (MemoryRanges)
    bool Valid() const { return memory != VK_NULL_HANDLE; }
};

// Suballocator over big blocks. Blocks of one memory type and one kind of contents are a pool, whose ranges are found by
// size (memory_ranges.h). The driver is asked for memory and given it back outside the lock: a thread waits for another
// one's new block only when nothing of the pool fits it. Thread-safe.
class MemoryAllocator
{
public:
    bool Init(Device* device);
    void Shutdown();
    // The memory type of a class among `typeBits` (~0u when none fits).
    u32 TypeFor(MemoryClass cls, u32 typeBits) const;
    bool Allocate(const VkMemoryRequirements& req, MemoryClass cls, bool dedicated, VkImage image, VkBuffer buffer,
        Allocation& out);
    // Memory of the driver for a TransientHeap, resident as a render target is.
    bool AllocateShared(VkDeviceSize size, u32 typeBits, Allocation& out);
    void Free(const Allocation& allocation); // call through DeferredReleaser when the GPU may still use it
    u64 BytesInUse(u32 heap) const;
    // What the renderer holds in system memory for the card to read or to write.
    u64 SystemBytes() const;
    // Video memory in blocks (their size and what is suballocated in them) and in allocations of their own.
    void Census(u64& blocks, u64& used, u64& own) const;
    // The local blocks by kind (Block::kind): their count, size and what is placed in them.
    void CensusKinds(u32 (&count)[8], u64 (&size)[8], u64 (&used)[8]) const;
    // The texture stream's emptying of its blocks (StreamedEvacuation in vk_api.h).
    u64 StreamedEvacuation();
    u64 StreamedEvacuationCandidate(u64 minSlack) const;
    bool StartStreamedEvacuation(u64 block, const u64* sizes, u32 count);
    bool IsCoherent(u32 type) const { return type < m_props.memoryTypeCount && (m_props.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); }
    bool hostVisibleDevice = false; // the Upload class lives in video memory

private:
    struct Block
    {
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
        VkDeviceSize used = 0;
        u8* cpu = nullptr;
        u32 pool = 0;
        u32 first = 0;         // the first of its ranges
        bool evacuate = false; // nothing new is placed in it: its chains move out and it goes back to the driver
    };
    struct Pool
    {
        u32 type = 0;
        u32 kind = 0;         // bit 0: buffers (else images), bit 1: small allocations, bit 2: streamed chains
        u32 blocks = 0;
        bool growing = false; // a thread is at the driver for a block of it
        MemoryRanges ranges;
    };
    u32 HeapOf(u32 type) const { return m_props.memoryTypes[type].heapIndex; }
    bool IsLocal(u32 type) const { return (m_props.memoryHeaps[HeapOf(type)].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0; }
    Pool& PoolOf(u32 type, u32 kind);
    // Memory of the driver, mapped where its type allows that, and back. Never under the lock.
    bool FromDriver(VkDeviceSize size, u32 type, float priority, const void* next, VkDeviceMemory& memory, u8*& cpu);
    void ToDriver(VkDeviceMemory memory, VkDeviceSize size, u32 type);
    bool AllocateDedicated(const VkMemoryRequirements& req, u32 type, VkImage image, VkBuffer buffer, Allocation& out);
    bool PlaceIn(Pool& pool, VkDeviceSize size, VkDeviceSize alignment, Allocation& out);
    // A block of the streamed chains of large images in video memory.
    bool StreamedBlock(const Block& b) const;
    bool AllocateInType(const VkMemoryRequirements& req, u32 type, bool dedicated, VkImage image, VkBuffer buffer,
        Allocation& out);
    // A type among `typeBits` outside video memory, for device resources once video memory is full (~0u when none).
    u32 SystemTypeFor(u32 typeBits) const;
    Device* m_device = nullptr;
    VkPhysicalDeviceMemoryProperties m_props{};
    u32 m_classType[u32(MemoryClass::Count)]{};
    mutable std::mutex m_lock;
    std::condition_variable m_grown; // a pool stopped growing
    std::vector<Block> m_blocks;
    std::vector<std::unique_ptr<Pool>> m_pools;
    // The streamed block being emptied and the scans it had so far; the blocks refused or let be lately, and the scans.
    VkDeviceMemory m_evacuating = VK_NULL_HANDLE;
    u32 m_evacuateRounds = 0;
    std::vector<VkDeviceMemory> m_evacuateRefused;
    u32 m_evacuateScan = 0;
    std::atomic<u64> m_heapUse[VK_MAX_MEMORY_HEAPS]{};
    // The driver refused new memory in the heap; cleared when memory of it goes back
    std::atomic<bool> m_heapFull[VK_MAX_MEMORY_HEAPS]{};
};

// A host-visible VkBuffer of creation-time data.
struct UploadPage
{
    VkBuffer buffer = VK_NULL_HANDLE;
    Allocation memory;
    VkDeviceSize size = 0;
    u64 frame = 0;           // the timeline value it waits for
    u32 writers = 0;         // copies being made into it outside the lock (InitUploader)
    bool dedicated = false;  // sized for one big request, destroyed instead of pooled
};

struct UploadAlloc
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    u8* cpu = nullptr;
    VkDeviceSize size = 0;
};

// Frame memory: constants, tables and staging copies of one frame lie in a few large host-visible buffers, and a context
// takes a piece of them at a time. A piece comes back once its frame's timeline value completed. The buffers stay, so a
// descriptor set that names one is right in the next frame too. Thread-safe.
class UploadPool
{
public:
    void Init(Device* device) { m_device = device; }
    void Shutdown();
    // Room for `size` bytes and some more. Nothing in `out` when there is no memory.
    bool Take(VkDeviceSize size, u64 frame, UploadAlloc& out);
    void EndFrame(u64 frame, u64 timelineValue);
    void Recycle();
    u64 BytesInUse() const { return m_bytesInUse.load(std::memory_order_relaxed); }

private:
    struct Block
    {
        VkBuffer buffer = VK_NULL_HANDLE; // none: the place is free
        Allocation memory;
        VkDeviceSize size = 0;
        u32 first = 0;      // its first range
        bool idle = true;   // nothing of it is taken
        u64 idleSince = 0;  // frame
    };
    struct Piece
    {
        u64 frame = 0;
        u32 range = 0, block = 0;
        VkDeviceSize size = 0;
    };
    // False when there is no memory. Another thread may have taken of the block by the time it returns.
    bool AddBlock(std::unique_lock<std::mutex>& lock, VkDeviceSize size);
    std::atomic<u64> m_bytesInUse{0};
    Device* m_device = nullptr;
    std::mutex m_lock;
    std::condition_variable m_added;
    bool m_adding = false; // a thread is asking the device for a block
    MemoryRanges m_ranges;
    std::vector<Block> m_blocks;
    std::vector<Piece> m_pieces;
    std::vector<std::pair<u64, u64>> m_frameValues; // frame -> timeline value
};

// A context's linear allocator over pieces of the pool (not thread-safe).
class UploadAllocator
{
public:
    void Init(UploadPool* pool) { m_pool = pool; }
    UploadAlloc Allocate(VkDeviceSize size, VkDeviceSize alignment, u64 frame);

private:
    UploadPool* m_pool = nullptr;
    UploadAlloc m_piece;
    VkDeviceSize m_used = 0;
    u64 m_frame = ~0ull;
};

// Creation-time data from any thread: copies recorded on a private command buffer of the transfer queue (or
// the graphics queue) and submitted before the immediate context's next submission, which waits for them.
// Thread-safe. The data may be the pages of a mapped file, so it is copied outside the lock: while one thread waits for
// the disk, the others and the frame that submits go on.
class InitUploader
{
public:
    bool Init(Device* device, u32 family, VkQueue queue, std::mutex* queueLock, bool transferQueue);
    void Shutdown();
    void UploadBuffer(VkBuffer dst, VkDeviceSize dstOffset, const void* data, VkDeviceSize size);
    // A part of a buffer that was made without data.
    void FillBuffer(VkBuffer dst, VkDeviceSize dstOffset, const void* data, VkDeviceSize size);
    // The whole buffer to zero (Direct3D 11 buffers start zeroed) without staging memory.
    void ZeroBuffer(VkBuffer dst);
    // Texture subresources from gvk::SubresourceData; the image goes from UNDEFINED to `finalLayout`.
    void UploadTexture(Resource& texture, u32 firstSubresource, u32 count, const gvk::SubresourceData* data,
        VkImageLayout finalLayout);
    // Image created without data: UNDEFINED -> `finalLayout` (and zero-filled when `clear`).
    void InitialLayout(Resource& texture, VkImageLayout finalLayout, bool clear);
    // Submits pending copies; returns the timeline value the graphics queue must wait for (0 = none pending).
    u64 Flush();
    // Once a frame: the pages the card has read go back, and after a while of no uploads the spare ones too.
    void Recycle();
    VkDeviceSize PageBytes();
    Timeline& timeline() { return m_timeline; }
    bool TransferQueue() const { return m_transfer; }
    u64 LastSubmitted() const { return m_lastSubmitted.load(std::memory_order_acquire); }

private:
    // Taken under the lock and filled outside of it: its page stays for as long as it has a writer.
    struct Room : UploadAlloc
    {
        UploadPage* page = nullptr;
    };
    Room Staging(VkDeviceSize size, VkDeviceSize alignment);
    // The room is filled, and what reads it is recorded before the lock is let go of.
    void Written(const Room& room);
    VkCommandBuffer Recording();
    bool TakeFinishedPages();
    Device* m_device = nullptr;
    u32 m_family = 0;
    VkQueue m_queue = VK_NULL_HANDLE;
    std::mutex* m_queueLock = nullptr;
    bool m_transfer = false;
    Timeline m_timeline;
    std::mutex m_lock;
    VkCommandPool m_pools[kFramesInFlight + 1]{};
    u64 m_poolValue[kFramesInFlight + 1]{};
    u32 m_poolIndex = 0;
    VkCommandBuffer m_cmd = VK_NULL_HANDLE;
    std::vector<UploadPage*> m_pagesInFlight; // (page->frame holds the timeline value it waits for)
    std::vector<UploadPage*> m_freePages;
    u64 m_idleFrames = 0;
    UploadPage* m_page = nullptr;
    VkDeviceSize m_pageOffset = 0;
    VkDeviceSize m_pendingBytes = 0;
    std::atomic<u64> m_lastSubmitted{0};
    std::vector<VkImageMemoryBarrier2> m_released; // ownership releases to the graphics family (transfer queue)
};

// ============================================================================================
// Descriptors (vk_infra.cpp)
// ============================================================================================

// What one descriptor set of a stage holds, from the shader's SPIR-V: binding -> descriptor type.
struct SetBinding
{
    u8 binding = 0;
    u8 type = 0;      // VkDescriptorType (small values only: SAMPLER..STORAGE_BUFFER_DYNAMIC, 1000150000 mapped to 15)
    u8 slot = 0;      // Direct3D 11 slot of its register class (the first one of an array)
    u8 cls = 0;       // 0 CB, 1 SRV, 2 sampler, 3 UAV, 4 UAV counter, 0xFF unknown (null descriptors)
    u8 count = 1;     // array size
    u8 viewType = 0;  // VkImageViewType the shader declares (images), 0xFF = a buffer
    u8 pad[2]{};
};
constexpr u8 kClassCB = 0, kClassSRV = 1, kClassSampler = 2, kClassUAV = 3, kClassCounter = 4, kClassUnknown = 0xFF;
constexpr u8 kTypeAccelerationStructure = 15;
inline VkDescriptorType VkTypeOf(u8 type)
{
    return type == kTypeAccelerationStructure ? VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR : VkDescriptorType(type);
}

// A descriptor set layout with its update template; entries are written as one array of DescriptorData.
struct SetLayout
{
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkDescriptorUpdateTemplate update = VK_NULL_HANDLE; // null for an empty layout
    std::vector<SetBinding> bindings;                    // sorted by binding
    bool bindless = false;                               // a pixel shader's that reads the device's bindless set too
    u64 hash = 0;
};

// The data of one template entry (the largest of the info structs).
union DescriptorData
{
    VkDescriptorImageInfo image;
    VkDescriptorBufferInfo buffer;
    VkBufferView texel;
    VkAccelerationStructureKHR accel;
};

struct PipelineLayout
{
    VkPipelineLayout layout = VK_NULL_HANDLE;
    const SetLayout* sets[kGraphicsStages]{}; // of the stages; compute: sets[0]
    u32 setCount = 0;                         // of `sets`: neither the shared nor the bindless set
    bool bindless = false;                    // graphics: the device's bindless set at kGraphicsBindlessSet
    u64 hash = 0;
};

// Layout objects by content (they live as long as the device). Thread-safe.
class LayoutCache
{
public:
    bool Init(Device* device);
    void Shutdown();
    const SetLayout* Set(Stage stage, const std::vector<SetBinding>& bindings, bool bindless = false);
    const SetLayout* Empty() const { return m_empty; }
    // The set of the shared blocks (constant_sets.h), kSharedSet of every graphics layout.
    const SetLayout* Shared() const { return m_shared; }
    // partial: a pipeline library's layout (absent stages are null, independent sets).
    const PipelineLayout* Graphics(const SetLayout* const (&sets)[kGraphicsStages], bool partial = false);
    // bindless: the device's bindless set at kComputeBindlessSet; pushBytes: a push-constant range from 0.
    const PipelineLayout* Compute(const SetLayout* set, bool bindless = false, u32 pushBytes = 0);

private:
    Device* m_device = nullptr;
    std::mutex m_lock;
    ByHash<SetLayout*> m_sets;
    ByHash<PipelineLayout*> m_layouts;
    const SetLayout* m_empty = nullptr;
    const SetLayout* m_shared = nullptr;
    const SetLayout* Make(VkShaderStageFlags stages, const std::vector<SetBinding>& bindings, bool bindless);
};

// Per-context descriptor pools, one chain per frame slot; reset when the slot comes round again.
class DescriptorAllocator
{
public:
    void Init(Device* device) { m_device = device; }
    void Shutdown();
    // A set that lives as long as the allocator.
    VkDescriptorSet Allocate(const SetLayout* layout);

private:
    VkDescriptorPool NewPool();
    Device* m_device = nullptr;
    std::vector<VkDescriptorPool> m_pools; // the last one has room
};

// Handles waiting for the descriptor sets that may name them (descriptor_sets.h). They go in the order they came: views
// before their image. Thread-safe.
class LateHandles
{
public:
    void Put(VkImage handle, u64 frame) { Put(Kind::Image, u64(handle), frame); }
    void Put(VkImageView handle, u64 frame) { Put(Kind::View, u64(handle), frame); }
    void Put(VkBuffer handle, u64 frame) { Put(Kind::Buffer, u64(handle), frame); }
    void Put(VkBufferView handle, u64 frame) { Put(Kind::TexelView, u64(handle), frame); }
    void Put(VkSampler handle, u64 frame) { Put(Kind::Sampler, u64(handle), frame); }
    void Put(VkAccelerationStructureKHR handle, u64 frame) { Put(Kind::Accel, u64(handle), frame); }
    void Collect(VkDevice device, u64 frame, bool all);

private:
    enum class Kind : u8
    {
        Image,
        View,
        Buffer,
        TexelView,
        Sampler,
        Accel
    };
    struct Entry
    {
        u64 handle;
        u64 frame;
        Kind kind;
    };
    void Put(Kind kind, u64 handle, u64 frame);
    std::mutex m_lock;
    std::deque<Entry> m_entries;
};

// Null resources for slots a shader reads that nothing is bound to (Direct3D 11 returns zeros there), where the
// device lacks robustness2 null descriptors.
struct NullResources
{
    VkImage image1d = VK_NULL_HANDLE, image2d = VK_NULL_HANDLE, image3d = VK_NULL_HANDLE; // 2D: 6 layers, cube-compatible
    Allocation memory1d, memory2d, memory3d;
    VkImageView view1d = VK_NULL_HANDLE, view1dArray = VK_NULL_HANDLE, view2d = VK_NULL_HANDLE,
                view2dArray = VK_NULL_HANDLE, view3d = VK_NULL_HANDLE, viewCube = VK_NULL_HANDLE,
                viewCubeArray = VK_NULL_HANDLE, storage2d = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE; // 64 KB of zeros: CBs, storage and texel buffers
    Allocation bufferMemory;
    VkBufferView texel = VK_NULL_HANDLE, storageTexel = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE; // Direct3D 11's default sampler state
    bool Init(Device* device);
    void Shutdown(Device* device);
    VkImageView ImageFor(VkImageViewType type, bool storage) const;
};

// ============================================================================================
// Queries (vk_infra.cpp)
// ============================================================================================

class QueryPoolSet
{
public:
    bool Init(Device* device);
    void Shutdown();
    struct Slot
    {
        VkQueryPool pool = VK_NULL_HANDLE;
        u32 index = 0;
    };
    Slot Allocate(VkQueryType type);       // host-reset before it is handed out
    void Free(VkQueryType type, const Slot& slot);

private:
    struct Pool
    {
        VkQueryPool pool = VK_NULL_HANDLE;
        std::vector<u32> free;
    };
    Device* m_device = nullptr;
    std::mutex m_lock;
    std::vector<Pool>& Pools(VkQueryType type);
    std::vector<Pool> m_timestamp;
    std::vector<Pool> m_statistics;
};

// The Vulkan query behind a type of the layer's. A counter runs from Begin to End inside renderings; a timestamp is
// written by its End.
inline VkQueryType PoolType(gvk::QueryType type)
{
    return type == gvk::QUERY_TIMESTAMP ? VK_QUERY_TYPE_TIMESTAMP : VK_QUERY_TYPE_PIPELINE_STATISTICS;
}
inline bool IsCounter(gvk::QueryType type)
{
    return type == gvk::QUERY_PIPELINE_STATISTICS;
}

// ============================================================================================
// COM plumbing (vk_objects.cpp)
// ============================================================================================

template <class Iface>
class DeviceChild : public Iface
{
public:
    u32 AddRef() override;
    u32 Release() override;
    void SetDebugName(const char* name) override;

    Device* Owner() const { return m_device; }
    // The holding (Context::Hold) of each context that has a reference to the object already. A context's own thread
    // is all that touches its element.
    u32 heldIn[kMaxContexts]{};

protected:
    explicit DeviceChild(Device* device) : m_device(device) {}
    virtual ~DeviceChild() = default;
    virtual void Destroy() { delete this; }
    // A command written before the last Release may bind the object when it runs: that binding holds it then,
    // and the Release ending it buries the object again. Only the last burial of an object nobody holds destroys.
    static void DestroyThunk(void* self)
    {
        auto* child = static_cast<DeviceChild*>(self);
        if (child->m_burials.fetch_sub(1, std::memory_order_acq_rel) == 1 &&
            child->m_refs.load(std::memory_order_acquire) == 0)
            child->Destroy();
    }
    virtual void OnDebugName(const char* /*name*/) {}

    Device* m_device;
    std::atomic<u32> m_refs{1};
    std::atomic<u32> m_burials{0};
};

// ============================================================================================
// Resources (vk_objects.cpp)
// ============================================================================================

// Tracked state of a subresource (or of a GPU-written buffer): its layout, the last write and the stages
// that were made to see it (reads after reads need no barrier, a write waits for the reads before it).
struct ImageState
{
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 writeStages = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 writeAccess = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 readStages = VK_PIPELINE_STAGE_2_NONE; // stages ordered after the last write
    VkAccessFlags2 readAccess = VK_ACCESS_2_NONE;                // accesses the last write was made visible to
};

// The barrier (if any) that orders an access after `state`, and the state after it. `attachmentOrder`:
// consecutive writes of the same attachment kind keep rasterization order and need none.
bool Transition(ImageState& state, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access,
    VkPipelineStageFlags2& srcStages, VkAccessFlags2& srcAccess, VkImageLayout& oldLayout);
bool IsWriteAccess(VkAccessFlags2 access);

// Subresources of a range: mips x array layers (the aspect follows the format).
struct SubRange
{
    u32 firstMip = 0, mipCount = 1;
    u32 firstLayer = 0, layerCount = 1;
};

// Persistent upload memory for the versions of dynamic buffers: a version stays valid until the buffer is
// mapped with DISCARD again (a buffer filled once is drawn for many frames), then it is retired and reused
// kFramesInFlight + 1 frames later. Size classes of 256 B << n inside 8 MB pages; bigger versions get
// their own VkBuffer. One heap per context; a version may be retired by another context (locked).
class DynamicHeap
{
public:
    explicit DynamicHeap(Device* device) : m_device(device) {}
    ~DynamicHeap();
    // A new version; `retire` (the version it replaces, when it came from this heap) goes in the same lock.
    bool Allocate(VkDeviceSize size, UploadAlloc& out, const UploadAlloc* retire);
    // True when the heap was orphaned and this was its last outstanding version (the caller deletes it).
    bool Retire(const UploadAlloc& alloc);
    // Retire for many versions of this heap in one lock (`items[i].first` is this heap).
    bool RetireMany(const std::pair<DynamicHeap*, UploadAlloc>* items, size_t count);
    // The owning context is gone: memory is released after the GPU; true when nothing is outstanding.
    bool Orphan();

private:
    static constexpr u32 kClassCount = 15; // 256 B .. 4 MB
    struct Retired
    {
        UploadAlloc alloc;
        u64 frame = 0;
    };
    struct Block
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        Allocation memory;
        VkDeviceSize size = 0;
    };
    static u32 ClassOf(VkDeviceSize size);
    bool CreateBlock(VkDeviceSize size, Block& out);
    void DropBlock(VkBuffer buffer);
    void PushRetired(const UploadAlloc& alloc);
    void Reclaim(u64 frame);
    Device* m_device;
    std::mutex m_lock;
    std::vector<Block> m_blocks;
    std::vector<UploadAlloc> m_free[kClassCount];
    std::vector<UploadAlloc> m_freeLarge;
    std::vector<Retired> m_retired; // ring
    size_t m_retiredHead = 0, m_retiredCount = 0;
    Block m_page;
    VkDeviceSize m_pageUsed = 0;
    u64 m_bytes = 0;
    u32 m_outstanding = 0;
    bool m_orphaned = false;
};

// The current CPU-written version of a dynamic buffer (upload memory). Replaced by every DISCARD map.
struct DynamicVersion
{
    UploadAlloc alloc;
    DynamicHeap* heap = nullptr; // null: frame memory (fallback) or nothing yet
    u32 version = 0;
};
void RetireDynamicVersion(Resource* resource);

// Memory that several images share by turns: the targets of a frame, each needed by a few passes only (vk_transient.cpp).
// Which image lies where is the renderer's plan (CreateTransientTexture). An image that is used while it does not hold
// its bytes takes them: every image that held some of them loses its contents, and the first barrier of the new holder,
// from no layout, waits for the last work on them. Its contents are undefined until it is written whole or cleared.
// Living references: the creator's, and one for each image until the card is done with it.
class TransientHeap
{
public:
    static TransientHeap* Create(Device* device, VkDeviceSize size, u32 typeBits);
    void Release();
    // Gives the image its place. False when its needs do not fit there.
    bool Place(Resource& image, const VkMemoryRequirements& needs, VkDeviceSize offset);
    // The recording thread's: the image takes its bytes.
    void Take(Resource& image);
    // The image goes. What it did to its bytes is still waited for by the next holder.
    void Leave(Resource& image);
    Device* Owner() const { return m_device; }
    // For the census: the memory, the images in it and what they would take each on its own.
    void Census(u64& size, u32& images, u64& together);

private:
    // Bytes, who holds them - or nobody any more - and the last work on them, which the next holder waits for.
    struct Span
    {
        VkDeviceSize begin = 0, end = 0;
        Resource* image = nullptr;
        VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 writes = VK_ACCESS_2_NONE;
    };
    TransientHeap(Device* device, const Allocation& memory);
    ~TransientHeap();
    static void Vacate(Span& span);
    Device* m_device;
    Allocation m_memory;
    std::atomic<u32> m_refs{1};
    std::mutex m_lock;
    std::vector<Span> m_spans; // disjoint
    size_t m_placed = 0;       // images ever placed: their ends bound the number of the spans
    u32 m_images = 0;
    u64 m_together = 0;
};

class Resource
{
public:
    gvk::ResourceDimension dimension = gvk::RESOURCE_DIMENSION_UNKNOWN;
    gvk::Usage usage = gvk::USAGE_DEFAULT;
    u32 bindFlags = 0;
    u32 cpuAccess = 0;
    u32 miscFlags = 0;

    // Images.
    VkImage image = VK_NULL_HANDLE;
    VkImageCreateInfo imageInfo{};
    gvk::Format format = gvk::FORMAT_UNKNOWN;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    u32 width = 1, height = 1, depth = 1;
    u32 mipLevels = 1;
    u32 arraySize = 1;
    u32 SubresourceCount() const { return mipLevels * arraySize; }
    u32 Subresource(u32 mip, u32 layer) const { return mip + layer * mipLevels; }
    // Tracked per subresource (owned by the immediate context's tracking). `uniform` = all in states[0].
    bool uniform = true;
    std::vector<ImageState> states;

    // Buffers.
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize bufferOffset = 0; // of the resource's bytes inside `buffer`
    u64 byteWidth = 0;
    VkDeviceAddress address = 0;
    // A buffer the GPU writes (UAV, stream out, copy destination): global memory barriers order its uses
    // (the immediate context tracks bufferState; deferred contexts track their own).
    bool gpuWritten = false;
    ImageState bufferState;

    Allocation memory;
    // An image whose memory is a share of a TransientHeap: whether it holds its bytes, and since which frame. The
    // immediate context's, as `states` is.
    TransientHeap* heap = nullptr;
    u64 heldSince = 0;
    u32 passes = 0; // of the frame, in which it may be used (SetFramePass)
    bool held = false;
    bool told = false; // the log heard that it was used out of its turn

    // Dynamic buffers (USAGE_DYNAMIC): current version; `current.version` changes on every DISCARD.
    DynamicVersion current;
    // The version the writer of the command stream mapped last (the recording thread takes it in order).
    DynamicVersion csCurrent;
    // The command list (its serial) that renamed the buffer last while the writer was ahead of the recording thread.
    u64 csRenamedIn = 0;
    // The stream position of the writer's last copy into this staging resource.
    u64 csWritePosition = 0;

    // Staging textures (USAGE_STAGING) and dynamic textures: CPU-visible linear memory per subresource.
    VkBuffer linear = VK_NULL_HANDLE;
    Allocation linearMemory;
    struct Footprint
    {
        VkDeviceSize offset = 0;
        u32 rowPitch = 0, depthPitch = 0;
        u32 width = 0, height = 0, depth = 0;
        u32 rows = 0;
    };
    std::vector<Footprint> footprints;
    u64 lastGpuWrite = 0;          // timeline value of the last copy into `linear` (readback)
    bool gpuWritePending = false;  // a copy was recorded into `linear` but not submitted

    // The engine's shading rate image as a rate attachment (made on first use).
    VkImageView rateView = VK_NULL_HANDLE;
    // Mip 0, layer 0 for an SDK's native work (PrepareNativeImage, made on first use).
    VkImageView nativeView = VK_NULL_HANDLE;

    bool IsBuffer() const { return dimension == gvk::RESOURCE_DIMENSION_BUFFER; }
    bool IsImage() const { return !IsBuffer(); }
    // A dynamic buffer: its bytes are the current upload version.
    bool Versioned() const { return usage == gvk::USAGE_DYNAMIC; }
    // The version a context binds. The recording thread takes the writer's versions in order (`current`); a
    // context that records while the writer is ahead of that thread binds what was mapped last (`csCurrent`):
    // what it draws from the engine's shared streams was written a moment ago through the writer.
    const DynamicVersion& Version(bool ahead) const { return ahead ? csCurrent : current; }
    VkBuffer BufferHandle(bool ahead) const { return Versioned() ? Version(ahead).alloc.buffer : buffer; }
    VkDeviceSize BufferBase(bool ahead) const { return Versioned() ? Version(ahead).alloc.offset : bufferOffset; }

    u64 id = 0; // unique, never reused (keys descriptor caches)
    // Where the record of the list each context has open may lie (StateTracker::LocalOf).
    u32 listRecord[kMaxContexts]{};
    // The video memory census (LogMemoryCensus): the engine's name of the resource and whether the device counts it.
    char censusName[xraccount::GoneBuffers::kName]{};
    const void* creator = nullptr; // the engine's code that created it, for a resource without a name
    bool counted = false;
    virtual ~Resource();
    static Resource* From(gvk::Resource* resource);
};

class Buffer final : public DeviceChild<gvk::Buffer>, public Resource
{
public:
    static gvk::Result Create(Device* device, const gvk::BufferDesc& desc, const gvk::SubresourceData* data, Buffer** out);
    void GetType(gvk::ResourceDimension* dim) override { *dim = gvk::RESOURCE_DIMENSION_BUFFER; }
    gvk::Texture2D* AsTexture2D() override { return nullptr; }
    void GetDesc(gvk::BufferDesc* desc) override { *desc = m_desc; }
    const gvk::BufferDesc& Desc() const { return m_desc; }

private:
    explicit Buffer(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    void OnDebugName(const char* name) override;
    gvk::BufferDesc m_desc{};
};

class Texture1D final : public DeviceChild<gvk::Texture1D>, public Resource
{
public:
    static gvk::Result Create(Device* device, const gvk::Texture1DDesc& desc, const gvk::SubresourceData* data, Texture1D** out);
    void GetType(gvk::ResourceDimension* dim) override { *dim = gvk::RESOURCE_DIMENSION_TEXTURE1D; }
    gvk::Texture2D* AsTexture2D() override { return nullptr; }
    void GetDesc(gvk::Texture1DDesc* desc) override { *desc = m_desc; }

private:
    explicit Texture1D(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    void OnDebugName(const char* name) override;
    gvk::Texture1DDesc m_desc{};
};

class Texture2D final : public DeviceChild<gvk::Texture2D>, public Resource
{
public:
    // With a heap the texture lies in it, at `offset`.
    static gvk::Result Create(Device* device, const gvk::Texture2DDesc& desc, const gvk::SubresourceData* data, Texture2D** out,
        TransientHeap* heap = nullptr, VkDeviceSize offset = 0);
    // Wraps a swap chain image (image set) or makes the back buffer proxy (image null).
    static Texture2D* CreateForSwapChain(Device* device, VkImage image, const gvk::Texture2DDesc& desc);
    void GetType(gvk::ResourceDimension* dim) override { *dim = gvk::RESOURCE_DIMENSION_TEXTURE2D; }
    gvk::Texture2D* AsTexture2D() override { return this; }
    void GetDesc(gvk::Texture2DDesc* desc) override { *desc = m_desc; }
    const gvk::Texture2DDesc& Desc() const { return m_desc; }

private:
    explicit Texture2D(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    void OnDebugName(const char* name) override;
    gvk::Texture2DDesc m_desc{};
    bool m_swapChainImage = false; // the image belongs to the swap chain
};

class Texture3D final : public DeviceChild<gvk::Texture3D>, public Resource
{
public:
    static gvk::Result Create(Device* device, const gvk::Texture3DDesc& desc, const gvk::SubresourceData* data, Texture3D** out);
    void GetType(gvk::ResourceDimension* dim) override { *dim = gvk::RESOURCE_DIMENSION_TEXTURE3D; }
    gvk::Texture2D* AsTexture2D() override { return nullptr; }
    void GetDesc(gvk::Texture3DDesc* desc) override { *desc = m_desc; }

private:
    explicit Texture3D(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    void OnDebugName(const char* name) override;
    gvk::Texture3DDesc m_desc{};
};

// Creates the image of a texture (all three dimensions) and fills it (vk_objects.cpp). One placed in a heap holds nothing
// before it takes its memory.
gvk::Result InitTexture(Device* device, Resource& r, gvk::ResourceDimension dim, u32 width, u32 height, u32 depth,
    u32 mips, u32 arraySize, gvk::Format format, gvk::Usage usage, u32 bind, u32 cpu, u32 misc,
    const gvk::SubresourceData* data, TransientHeap* heap = nullptr, VkDeviceSize offset = 0);
// What the image of such a texture asks of memory, and whether it takes none but its own (vk_objects.cpp).
bool NeedsOf(Device* device, const gvk::Texture2DDesc& desc, VkMemoryRequirements& needs, bool& alone);
void ReleaseResourceStorage(Device* device, Resource& r);
// The program and offset of the code that created an unnamed resource ("xrEngine.exe+0x1A2B3C", resolved offline with
// its symbols; vk_native.cpp).
std::string CreatorOf(const void* address);

// ============================================================================================
// Views (vk_objects.cpp)
// ============================================================================================

enum class ViewKind : u8
{
    SRV,
    RTV,
    DSV,
    UAV
};

class View
{
public:
    ViewKind kind = ViewKind::SRV;
    gvk::Resource* resourceIface = nullptr; // AddRef'd
    Resource* resource = nullptr;
    SubRange range;
    gvk::Format format = gvk::FORMAT_UNKNOWN;
    // Images: the view.
    VkImageView imageView = VK_NULL_HANDLE;
    VkImageViewType viewType = VK_IMAGE_VIEW_TYPE_2D;
    VkImageViewCreateInfo viewInfo{};  // what imageView was made from (adapted views reuse it)
    // The view as the shader declares it (2D <-> 2D array, cube <-> 2D array, 1D <-> 1D array over the
    // same range); Direct3D 11 drivers tolerate such mismatches, Vulkan does not. Null when impossible.
    VkImageView ImageViewFor(VkImageViewType declared);
    struct Adapted
    {
        VkImageViewType type;
        VkImageView view;
    };
    std::vector<Adapted> adapted;
    std::mutex adaptLock;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    // DSV read-only flags (gvk::DSV_READ_ONLY_DEPTH/STENCIL).
    u32 dsvFlags = 0;
    // Buffers: typed views (texel buffer views; a dynamic buffer's view follows its version), raw and
    // structured views (a byte range of the buffer).
    VkBufferView texelView = VK_NULL_HANDLE;
    VkAccelerationStructureKHR accel = VK_NULL_HANDLE; // an acceleration structure SRV (vk_native.cpp)
    VkDeviceSize bufferOffset = 0; // of the view inside the resource's bytes
    VkDeviceSize bufferRange = 0;
    bool structured = false;       // raw or structured (storage buffer) rather than typed
    // UAV counter (append/consume/counter structured buffers): its own small device buffer.
    VkBuffer counter = VK_NULL_HANDLE;
    Allocation counterMemory;
    u64 id = 0;
    Device* owner = nullptr;

    virtual ~View();
    // Defers the destruction of the Vulkan views and drops the resource reference.
    void ReleaseViews(Device* device);
    Device* Owner() const;
    static View* From(gvk::ShaderResourceView* view);
    static View* From(gvk::RenderTargetView* view);
    static View* From(gvk::DepthStencilView* view);
    static View* From(gvk::UnorderedAccessView* view);
};

class ShaderResourceView final : public DeviceChild<gvk::ShaderResourceView>, public View
{
public:
    static gvk::Result Create(Device* device, gvk::Resource* resource, const gvk::ShaderResourceViewDesc* desc, ShaderResourceView** out);
    void GetResource(gvk::Resource** resource) override;
    void GetDesc(gvk::ShaderResourceViewDesc* desc) override { *desc = m_desc; }

private:
    explicit ShaderResourceView(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    gvk::ShaderResourceViewDesc m_desc{};
};

class RenderTargetView final : public DeviceChild<gvk::RenderTargetView>, public View
{
public:
    static gvk::Result Create(Device* device, gvk::Resource* resource, const gvk::RenderTargetViewDesc* desc, RenderTargetView** out);
    void GetResource(gvk::Resource** resource) override;
    void GetDesc(gvk::RenderTargetViewDesc* desc) override { *desc = m_desc; }

private:
    explicit RenderTargetView(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    gvk::RenderTargetViewDesc m_desc{};
};

class DepthStencilView final : public DeviceChild<gvk::DepthStencilView>, public View
{
public:
    static gvk::Result Create(Device* device, gvk::Resource* resource, const gvk::DepthStencilViewDesc* desc, DepthStencilView** out);
    void GetResource(gvk::Resource** resource) override;
    void GetDesc(gvk::DepthStencilViewDesc* desc) override { *desc = m_desc; }

private:
    explicit DepthStencilView(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    gvk::DepthStencilViewDesc m_desc{};
};

class UnorderedAccessView final : public DeviceChild<gvk::UnorderedAccessView>, public View
{
public:
    static gvk::Result Create(Device* device, gvk::Resource* resource, const gvk::UnorderedAccessViewDesc* desc, UnorderedAccessView** out);
    void GetResource(gvk::Resource** resource) override;
    void GetDesc(gvk::UnorderedAccessViewDesc* desc) override { *desc = m_desc; }
    u32 uavFlags = 0;

private:
    explicit UnorderedAccessView(Device* device) : DeviceChild(device) {}
    void Destroy() override;
    gvk::UnorderedAccessViewDesc m_desc{};
};

// ============================================================================================
// State objects, shaders, input layouts (vk_device.cpp). Identical descriptions return the same object.
// ============================================================================================

class BlendState final : public DeviceChild<gvk::BlendState>
{
public:
    void GetDesc(gvk::BlendDesc* desc) override { *desc = desc11; }
    gvk::BlendDesc desc11{};
    VkPipelineColorBlendAttachmentState attachments[kMaxRTVs]{};
    bool alphaToCoverage = false;
    u64 hash = 0;
    explicit BlendState(Device* device) : DeviceChild(device) {}
};

class DepthStencilState final : public DeviceChild<gvk::DepthStencilState>
{
public:
    void GetDesc(gvk::DepthStencilDesc* desc) override { *desc = desc11; }
    gvk::DepthStencilDesc desc11{};
    bool depthTest = false, depthWrite = false, stencilTest = false;
    VkCompareOp depthCompare = VK_COMPARE_OP_LESS;
    VkStencilOpState front{}, back{};
    explicit DepthStencilState(Device* device) : DeviceChild(device) {}
};

class RasterizerState final : public DeviceChild<gvk::RasterizerState>
{
public:
    void GetDesc(gvk::RasterizerDesc* desc) override { *desc = desc11; }
    gvk::RasterizerDesc desc11{};
    VkPolygonMode polygon = VK_POLYGON_MODE_FILL;
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    VkFrontFace front = VK_FRONT_FACE_CLOCKWISE;
    bool depthBias = false, depthClamp = false, scissor = false;
    u64 hash = 0;
    explicit RasterizerState(Device* device) : DeviceChild(device) {}
};

class SamplerState final : public DeviceChild<gvk::SamplerState>
{
public:
    void GetDesc(gvk::SamplerDesc* desc) override { *desc = desc11; }
    gvk::SamplerDesc desc11{};
    VkSampler sampler = VK_NULL_HANDLE;
    u32 id = 0;
    explicit SamplerState(Device* device) : DeviceChild(device) {}

protected:
    void Destroy() override;
};

// What a shader binds (from its SPIR-V) and how its interface is laid out.
struct ShaderInterface
{
    std::vector<SetBinding> bindings; // sorted by binding
    u16 cbMask = 0;                   // the slots in the stage's set
    u16 dynamicMask = 0;              // of these, the ones whose offsets are given as the set is bound
    u16 sharedMask = 0;               // the slots of the shared blocks
    u8 sharedBlocks = 0;              // the shared blocks it reads, a bit each
    u8 sharedSlots[kSharedBlockCount]{}; // and the slot of each
    u32 srvMask = 0;
    u16 samplerMask = 0;
    u8 uavMask = 0;
    // A stage input or output with a Location (DXC names them in.var.<SEMANTIC> / out.var.<SEMANTIC>).
    struct Var
    {
        std::string semantic;   // upper-case, without the index
        u32 index = 0;          // semantic index
        u32 location = 0;
        u32 locations = 1;      // matrices and arrays of the per-vertex element take several
        u32 components = 4;
        bool integer = false;
        bool patch = false;     // per-patch (tessellation)
        u32 locationWord = 0;   // word offset of the Location literal in Shader::spirv (for relinking)
    };
    std::vector<Var> inputs;    // VS: vertex attributes
    std::vector<Var> outputs;   // PS: render targets
    u32 localSize[3]{1, 1, 1};  // compute workgroup size
    bool sampleShading = false; // reads SV_SampleIndex or interpolates at sample
    bool bindless = false;      // compute, pixel: declares the device's bindless arrays (kBindlessSet)
    u32 pushConstants = 0;      // compute: bytes of its push-constant block (kRtPushConstantBytes at most)
};

class Shader
{
public:
    Stage stage = Stage::VS;
    std::vector<u32> spirv; // patched: the stage's descriptor set, semantic locations, no reflection decorations
    std::vector<u8> signature; // a vertex shader's container (its input signature for CreateInputLayout)
    ShaderInterface iface;
    const SetLayout* setLayout = nullptr;
    std::string entry = "main";
    u64 hash = 0;
    const PipelineLayout* computeLayout = nullptr;
    std::string name;
    virtual ~Shader();
};

// A live graphics shader for the pipeline prewarm (vk_prewarm.cpp): the object's counter lets a job hold it while
// it builds, unless its last reference already went.
struct ShaderRef
{
    Shader* shader = nullptr;
    Device* device = nullptr;
    std::atomic<u32>* refs = nullptr;
    gvk::Object* object = nullptr;
};
void PublishShader(const ShaderRef& ref);
void WithdrawShader(const Shader* shader);
void WithdrawShaders(const Device* device); // its pipeline cache goes: a shader it leaked is not used again
bool OnPrewarmThread();
// The debug name a shader got after it was published: read and written under one lock.
std::string ShaderName(const Shader* shader);
void SetShaderName(Shader* shader, const char* name);

template <class Iface, Stage S>
class ShaderObject final : public DeviceChild<Iface>, public Shader
{
public:
    explicit ShaderObject(Device* device) : DeviceChild<Iface>(device) { stage = S; }
    // Once it is whole: the prewarm may build pipelines of it.
    void Publish() { PublishShader({this, this->m_device, &this->m_refs, static_cast<Iface*>(this)}); }

protected:
    void OnDebugName(const char* debugName) override { SetShaderName(this, debugName); }
    void Destroy() override;
};
using VertexShader = ShaderObject<gvk::VertexShader, Stage::VS>;
using HullShader = ShaderObject<gvk::HullShader, Stage::HS>;
using DomainShader = ShaderObject<gvk::DomainShader, Stage::DS>;
using GeometryShader = ShaderObject<gvk::GeometryShader, Stage::GS>;
using PixelShader = ShaderObject<gvk::PixelShader, Stage::PS>;
using ComputeShader = ShaderObject<gvk::ComputeShader, Stage::CS>;

class InputLayout final : public DeviceChild<gvk::InputLayout>
{
public:
    struct Element
    {
        std::string semantic; // upper-case
        u32 index = 0;
        VkFormat format = VK_FORMAT_UNDEFINED;
        u32 slot = 0;
        u32 offset = 0;       // resolved APPEND_ALIGNED
        bool instance = false;
        u32 stepRate = 1;
    };
    std::vector<Element> elements;
    u32 slotMask = 0;
    bool slotInstance[kMaxVBs]{};
    u32 slotStepRate[kMaxVBs]{};
    u64 hash = 0;
    // The description it was made from: the pipeline journal makes it again (vk_prewarm.cpp).
    std::vector<gvk::InputElementDesc> desc11; // SemanticName points into `names11`
    std::vector<std::string> names11;
    explicit InputLayout(Device* device) : DeviceChild(device) {}
};

// ============================================================================================
// SPIR-V (vk_spirv.cpp)
// ============================================================================================

// The interface of a container's module from its reflection (bindings, stage inputs and outputs, workgroup size)
// and its SPIR-V with every descriptor set of space 0 moved to the stage's and the bindless set to the layout's. The
// bindings stay as compiled: class base plus register. A graphics shader's shared blocks go to the shared set.
bool PrepareShader(const gvk::shader::ContainerView& view, Stage stage, const DynamicShares& shares, SharedLayouts& shared,
    std::vector<u32>& out, ShaderInterface& iface, std::string& entry, std::string& error);
// A copy of `consumer`'s SPIR-V whose inputs sit at the locations `producer` writes the same semantics to;
// false (and `out` untouched) when they already agree.
bool RelinkInputs(const Shader& producer, const Shader& consumer, std::vector<u32>& out);
// The abilities (gvk::shader::Ability) a module asks for that the device lacks (empty = fine).
std::string MissingAbilities(Device* device, u64 abilities);

// ============================================================================================
// Pipelines (vk_infra.cpp)
// ============================================================================================

// The shaders of the graphics stages and what follows from them alone.
struct GraphicsStages
{
    Shader* vs = nullptr;
    Shader* hs = nullptr;
    Shader* ds = nullptr;
    Shader* gs = nullptr;
    Shader* ps = nullptr;
    const PipelineLayout* layout = nullptr; // of the stages' set layouts
    u64 hash = 0;                           // of the stages' contents and of the layout
    // Fills the layout and the hash. False when the device refused the layout.
    bool Resolve(LayoutCache& layouts);
};

// Everything a graphics pipeline depends on that the device does not let be dynamic.
struct GraphicsPipelineDesc : GraphicsStages
{
    InputLayout* inputLayout = nullptr;   // null with dynamic vertex input
    u32 vbStrides[kMaxVBs]{};             // with a static input layout: the bound strides
    BlendState* blend = nullptr;          // null with EDS3 colour blend state (or Direct3D 11 default)
    RasterizerState* raster = nullptr;    // polygon mode, depth clamp (unless EDS3)
    u32 sampleMask = 0xffffffff;          // unless EDS3
    VkPrimitiveTopology topologyClass = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; // the class; the exact topology is dynamic
    u32 patchPoints = 0;
    u32 numRTVs = 0;
    VkFormat rtvFormats[kMaxRTVs]{};
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkFormat stencilFormat = VK_FORMAT_UNDEFINED;
    bool alphaToCoverage = false;         // unless EDS3
    bool shadingRate = false;             // attachment shading rate used
    u64 Hash() const; // of the content: objects made again alike have the pipeline there is
    bool operator==(const GraphicsPipelineDesc& o) const;
    u64 Content() const; // the content hashes of the state objects it points to
};

class Program final : public DeviceChild<gvk::Program>
{
public:
    explicit Program(Device* device) : DeviceChild(device) {}
    // Takes hold of the shaders and works out what follows from them. False when they make no program.
    bool Make(const gvk::ProgramDesc& desc);
    const GraphicsStages& Stages() const { return m_stages; }

protected:
    void Destroy() override;

private:
    gvk::ProgramDesc m_desc; // AddRef'd
    GraphicsStages m_stages;
};

// Whether the physical device of those properties is that adapter.
bool Is(const AdapterId& adapter, const VkPhysicalDeviceIDProperties& device);
// Empty for a file that is not there, does not read or is larger than `most`.
std::vector<u8> ReadWholeFile(const std::filesystem::path& path, size_t most);

// Pipelines by content + the persistent VkPipelineCache. Thread-safe.
class PipelineCache
{
public:
    bool Init(Device* device, const std::filesystem::path& path);
    void Shutdown(); // saves
    void Save();
    // Returns null (and logs once) when the driver refuses the state.
    VkPipeline Graphics(const GraphicsPipelineDesc& desc, u64 hash);
    VkPipeline Compute(Shader* cs, const PipelineLayout* layout);
    // Builds in the background the graphics pipelines the journal (next to the cache file) and the release's
    // journal (`shipped`, read once per device) hold whose shaders exist now. Returns at once; called as a level's
    // shaders were created and again as its precache ends (vk_prewarm.cpp).
    void Prewarm(const void* shipped, size_t shippedSize);
    VkPipelineCache Handle() const { return m_cacheLost.load(std::memory_order_acquire) ? VK_NULL_HANDLE : m_cache; }
    u32 Count() const { return m_count.load(); }

    // Grows whenever an optimized pipeline replaced a fast-linked one: contexts look their pipeline up again.
    u64 Generation() const { return m_generation.load(std::memory_order_acquire); }

private:
    struct Optimizer;
    VkPipeline CreateGraphics(const GraphicsPipelineDesc& desc);
    VkPipeline LinkGraphics(const GraphicsPipelineDesc& desc, u64 hash);
    VkPipeline Library(ByHash<VkPipeline>& map, u64 key, const std::function<VkPipeline()>& create);
    const PipelineLayout* PartialLayout(const PipelineLayout* full, bool preRaster);
    void SendLink();
    void OptimizeNext();

    // ---- the journal and the prewarm (vk_prewarm.cpp) ----
    struct Journal;
    Journal* m_journal = nullptr;
    std::atomic<u32> m_builtOnDemand{0}; // by a context, the draw waiting
    // Built by the prewarm, not drawn yet (m_lock); the count spares the cached lookups the set.
    std::unordered_set<u64> m_unconfirmed;
    std::atomic<u32> m_unconfirmedCount{0};
    void OpenJournal();
    void CloseJournal(); // stops the prewarm; the caller saves
    void FreeJournal();
    void Record(const GraphicsPipelineDesc& desc, u64 hash);
    void SaveJournal();
    void SendPrewarm();
    void PrewarmNext(u64 key);
    void PrewarmOne(u64 key);
    Device* m_device = nullptr;
    VkPipelineCache m_cache = VK_NULL_HANDLE;
    std::atomic<bool> m_cacheLost{false}; // the driver faulted inside it: neither used, saved nor destroyed
    std::filesystem::path m_path;
    std::shared_mutex m_lock;
    ByHash<VkPipeline> m_pipelines;
    ByHash<VkPipeline> m_vertexInput, m_preRaster, m_fragment, m_output; // libraries
    std::vector<VkPipeline> m_retired; // fast-linked pipelines an optimized one replaced
    Optimizer* m_optimizer = nullptr;
    std::atomic<u64> m_generation{0};
    std::atomic<u32> m_count{0};
    std::atomic<u64> m_compileNs{0};
    size_t m_loadedBytes = 0;
};

// ============================================================================================
// Queries and command lists (vk_objects.cpp)
// ============================================================================================

class Query final : public DeviceChild<gvk::Query>
{
public:
    static gvk::Result Create(Device* device, const gvk::QueryDesc& desc, Query** out);
    u32 GetDataSize();
    void GetDesc(gvk::QueryDesc* desc) override { *desc = m_desc; }

    gvk::QueryDesc m_desc{};
    QueryPoolSet::Slot slot;      // counter / timestamp
    // Timeline value of the submission that carries the End(); 0 = ended in a buffer not yet submitted,
    // ~0ull = never ended.
    u64 value = ~0ull;
    bool active = false;
    bool begun = false;    // the Vulkan query is open in the current rendering instance
    bool slotUsed = false; // slot holds a result (it was begun and ended)
    // A counter the immediate context had to end across a rendering instance or a submission continues in more
    // slots; the result is the sum.
    std::vector<QueryPoolSet::Slot> parts;
    void FreeSlots(); // after the GPU
    // The writer's view while the recording thread runs: begun, ended, and the stream position of the End.
    bool csActive = false;
    bool csEnded = false;
    u64 csEndPosition = 0;

private:
    explicit Query(Device* device) : DeviceChild(device) {}
    void Destroy() override;
};

// GetData of a query whose End reached a submission: gvk::Result::NotReady while the GPU has not passed it.
gvk::Result ReadQueryResult(Device* device, Query* q, void* data, u32 size);

// Recorded work of a deferred context (FinishCommandList).
class CommandList final : public DeviceChild<gvk::CommandList>
{
public:
    std::vector<VkCommandBuffer> buffers;  // closed primaries, in order
    Context* recordedBy = nullptr;         // AddRef'd; gets the buffers back once they were submitted
    std::vector<Query*> endedQueries;      // AddRef'd: queries ended in the list (their value is set at execution)
    std::vector<QueryPoolSet::Slot> statistics; // what the list's renderings count for the query open at its execution
    // The first access of each tracked subresource (what the immediate context makes ready before the
    // list runs) and the state the list leaves it in.
    struct Requirement
    {
        Resource* resource;
        u32 subresource;               // ~0u = all of them
        VkImageLayout layout;          // UNDEFINED for buffers
        VkPipelineStageFlags2 stages;
        VkAccessFlags2 access;
        ImageState last;
        bool written = false;          // the list transitioned or wrote it: `last` replaces the tracked state
    };
    std::vector<Requirement> requirements;
    std::vector<Resource*> pendingReadback; // staging copies recorded in the list
    // Buffers the list wrote (the immediate context orders their next use after the list).
    std::vector<Resource*> writtenBuffers;
    // The versions of dynamic buffers the list made. Recorded ahead of the recording thread, the last version of
    // each buffer becomes that thread's when the list executes (AddRef'd); the versions the list replaced are
    // retired at its execution, in the frame whose commands read them last.
    struct Rename
    {
        Resource* resource;
        UploadAlloc alloc;
        DynamicHeap* heap;
    };
    std::vector<Rename> renames;
    std::vector<std::pair<DynamicHeap*, UploadAlloc>> retired;
    bool holdsFrame = false; // Device::HoldFrame
    explicit CommandList(Device* device) : DeviceChild(device) {}

protected:
    void Destroy() override;
};

void ReleaseStagingReferences(std::vector<Resource*>& resources);
// The versions of a list that will not execute: the last ones stay the buffers', the replaced ones are retired.
void DropListVersions(std::vector<CommandList::Rename>& renames,
    std::vector<std::pair<DynamicHeap*, UploadAlloc>>& retired);

// ============================================================================================
// Context (vk_context_state.cpp + vk_context_ops.cpp)
// ============================================================================================

struct StageBindings
{
    Shader* shader = nullptr;                         // of the bound program, or the compute shader
    gvk::Constants cb[kMaxCBs]{};
    gvk::ShaderResourceView* srv[kMaxSRVs]{};        // held
    u32 srvOutputs = 0;                               // the slots whose resource can also be an output
    u32 met = 0;                                      // the slots the stage may read as things are (Applied::readsDirty)
    gvk::SamplerState* samplers[kMaxSamplers]{};     // held
    bool dirty = true;                                // the set must be written again
    bool offsetsDirty = true;                         // only the dynamic offsets changed
    VkDescriptorSet set = VK_NULL_HANDLE;             // the last written set (valid while !dirty)
    u32 dynamicOffsets[kMaxCBs]{};                    // in the order of the set's dynamic bindings
    u32 dynamicCount = 0;
};

// Per-context state tracking: the immediate context works on Resource::states; a deferred context keeps its
// own record of every resource it touches and of the first requirement of every subresource. A list asks for the
// same textures draw after draw, so the resource says where its record lies and a read that asks nothing
// new of a resource the list has only read ends there, whatever the number of its mips and layers.
class StateTracker
{
public:
    void Init(Context* context, u32 mark, bool deferred)
    {
        m_context = context;
        m_mark = mark;
        m_deferred = deferred;
    }
    // Brings the subresources to `layout` for an access at `stages`/`access`; appends image barriers.
    void Require(Resource* resource, const SubRange& range, VkImageLayout layout, VkPipelineStageFlags2 stages,
        VkAccessFlags2 access, std::vector<VkImageMemoryBarrier2>& barriers);
    // A GPU-written buffer: the source scope of the memory barrier it needs (false: none).
    bool RequireBuffer(Resource* resource, VkPipelineStageFlags2 stages, VkAccessFlags2 access,
        VkPipelineStageFlags2& srcStages, VkAccessFlags2& srcAccess);
    void Harvest(std::vector<CommandList::Requirement>& out);
    void Reset();

private:
    // A list's record of one resource. Its subresources lie in m_first / m_current / m_touched from `base` on:
    // the first access of each (the list's entry requirement), its state now, and 0 untouched, 1 only read in the
    // entry layout, 2 transitioned or written. A resource that is only ever read whole - nearly every texture - has none
    // of that (`base` is kWhole): `onlyRead` and what goes with it say everything.
    struct Local
    {
        static constexpr u32 kWhole = ~0u;
        Resource* resource = nullptr;
        u32 base = kWhole;
        u32 count = 0;
        // Every subresource has only been read, in `layout`, by at least `stages` and `access`.
        bool onlyRead = false;
        VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2 access = VK_ACCESS_2_NONE;
    };
    // The record of a resource, null when the list has none yet.
    Local* Find(const Resource* resource);
    Local& LocalOf(Resource* resource, u32 count);
    // A read the record already covers whole.
    static bool Covered(const Local& local, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access);
    // A read of all of a resource that is not split: true when the record took it in.
    static bool ReadWhole(Local& local, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access);
    // Gives every subresource a record of its own.
    void Split(Local& local);
    // Sets `onlyRead` and what goes with it from the subresources.
    void Summarize(Local& local);
    // One subresource of a list's record.
    bool Access(Local& local, u32 sub, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access,
        VkPipelineStageFlags2& srcStages, VkAccessFlags2& srcAccess, VkImageLayout& oldLayout);
    Context* m_context = nullptr;
    u32 m_mark = 0; // Context::Mark
    bool m_deferred = false;
    std::vector<Local> m_locals;      // in the order of first use
    std::vector<ImageState> m_first;
    std::vector<ImageState> m_current;
    std::vector<u8> m_touched;
};

// A texture update copied into upload memory: what the recording thread copies into the image.
struct ImageUpload
{
    u32 mip = 0, layer = 0;
    VkOffset3D offset{};
    VkExtent3D extent{};
    UploadAlloc staging;
};
// A colour clear's value as the view's format takes it.
VkClearColorValue ColorValue(VkFormat format, const float color[4]);
// Copies constants into `upload` (any thread with its own allocator).
bool WriteFrameConstants(UploadAllocator& upload, u64 frame, const void* data, u32 bytes, gvk::Constants& out);
// Copies UpdateSubresource data of a texture into `upload` (any thread with its own allocator).
bool StageImageUpload(Resource* d, u32 dstSub, const gvk::Box* box, const void* data, u32 rowPitch, u32 depthPitch,
    UploadAllocator& upload, u64 frame, ImageUpload& out);

class Context final : public DeviceChild<gvk::Context>
{
public:
    Context(Device* device, bool deferred, u32 index);
    ~Context() override;

    // ---- gvk::Context ----
    u64 Frame() override;
    bool WriteConstants(const void* data, u32 bytes, gvk::Constants& constants) override;
    void SetConstants(const gvk::ConstantBinding* bindings, u32 count) override;
    void SetShaderResources(gvk::Stage stage, u32 start, u32 num, gvk::ShaderResourceView* const* views) override;
    void SetSamplers(gvk::Stage stage, u32 start, u32 num, gvk::SamplerState* const* samplers) override;
    void SetProgram(gvk::Program* next) override;
    void DrawIndexed(u32 indexCount, u32 startIndex, int baseVertex) override;
    void Draw(u32 vertexCount, u32 startVertex) override;
    void IASetInputLayout(gvk::InputLayout* layout) override;
    void IASetVertexBuffers(u32 start, u32 num, gvk::Buffer* const* buffers, const u32* strides, const u32* offsets) override;
    void IASetIndexBuffer(gvk::Buffer* buffer, gvk::Format format, u32 offset) override;
    void DrawIndexedInstanced(u32 indexCountPerInstance, u32 instanceCount, u32 startIndex, int baseVertex, u32 startInstance) override;
    void IASetPrimitiveTopology(gvk::PrimitiveTopology topology) override;
    void BeginPass(const gvk::PassDesc& desc) override;
    void EndPass() override;
    void OMSetBlendState(gvk::BlendState* state, const float blendFactor[4], u32 sampleMask) override;
    void OMSetDepthStencilState(gvk::DepthStencilState* state, u32 stencilRef) override;
    void Dispatch(u32 x, u32 y, u32 z) override;
    void DispatchIndirect(gvk::Buffer* args, u32 offset) override;
    void RSSetState(gvk::RasterizerState* state) override;
    void RSSetViewports(u32 num, const gvk::Viewport* viewports) override;
    void RSSetScissorRects(u32 num, const gvk::Rect* rects) override;
    void CSSetUnorderedAccessViews(u32 start, u32 num, gvk::UnorderedAccessView* const* uavs, const u32* counts) override;
    void CSSetShader(gvk::ComputeShader* shader) override;
    gvk::DeviceContextType GetType() override;

    gvk::Result Map(gvk::Resource* resource, u32 subresource, gvk::Map type, u32 flags, gvk::MappedSubresource* mapped) override;
    void Unmap(gvk::Resource* resource, u32 subresource) override;
    void Begin(gvk::Asynchronous* async) override;
    void End(gvk::Asynchronous* async) override;
    gvk::Result GetData(gvk::Asynchronous* async, void* data, u32 size, u32 flags) override;
    void CopySubresourceRegion(gvk::Resource* dst, u32 dstSub, u32 x, u32 y, u32 z,
        gvk::Resource* src, u32 srcSub, const gvk::Box* box) override;
    void CopyResource(gvk::Resource* dst, gvk::Resource* src) override;
    void GenerateMips(gvk::Resource* resource) override;
    void UpdateSubresource(gvk::Resource* dst, u32 dstSub, const gvk::Box* box,
        const void* data, u32 rowPitch, u32 depthPitch) override;
    void ClearView(gvk::RenderTargetView* rtv, const float color[4]) override;
    void ClearUnorderedAccessViewUint(gvk::UnorderedAccessView* uav, const u32 values[4]) override;
    void ClearUnorderedAccessViewFloat(gvk::UnorderedAccessView* uav, const float values[4]) override;
    void ClearView(gvk::DepthStencilView* dsv, u32 flags, float depth, u8 stencil) override;
    void ExecuteCommandList(gvk::CommandList* list, BOOL restoreState) override;
    void ClearState() override;
    void Flush() override;
    gvk::Result FinishCommandList(BOOL restoreState, gvk::CommandList** list) override;
    gvk::UserDefinedAnnotation* Annotation() override;

    // ---- internal ----
    bool IsDeferred() const { return m_deferred; }
    u32 Index() const { return m_index; }
    // The context's element of what objects keep for every context.
    u32 Mark() const { return m_deferred ? m_index : kMaxContexts - 1; }
    Device* device() const { return m_device; }

    // vk_context_ops.cpp: command buffers
    VkCommandBuffer Cmd(); // the open command buffer (opens one: everything applied is invalid then)
    bool HasOpenCmd() const { return m_cmd != VK_NULL_HANDLE; }
    // Immediate only: submits the recorded work and the queued deferred buffers in one vkQueueSubmit2;
    // returns its timeline value. The swap chain passes its binary semaphores for the frame's last one.
    u64 Submit(VkSemaphore waitAcquire = VK_NULL_HANDLE, VkSemaphore signalPresent = VK_NULL_HANDLE);
    // Buffers of this context come back once the submission with `value` completed (0 = never submitted).
    void ReturnBuffers(std::vector<VkCommandBuffer>& buffers, u64 value);
    // Rendering (dynamic rendering, begun lazily at a draw with the bound targets).
    void EndRendering();
    bool BeginRendering();
    bool InRendering() const { return m_rendering; }
    // Barriers: tracked images to a layout, GPU-written buffers by one merged memory barrier; all
    // collected and recorded in one vkCmdPipelineBarrier2 by FlushBarriers (DOOM's batching).
    void RequireImage(Resource* resource, const SubRange& range, VkImageLayout layout, VkPipelineStageFlags2 stages,
        VkAccessFlags2 access);
    void RequireImageAll(Resource* resource, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access);
    void RequireBuffer(Resource* resource, VkPipelineStageFlags2 stages, VkAccessFlags2 access);
    bool BarriersPending() const { return !imageBarriers.empty() || memoryBarrierPending; }
    void FlushBarriers();
    void InvalidateApplied();
    // The layouts the layer keeps a resource in for each use (storage-capable images stay in GENERAL).
    static VkImageLayout ReadLayout(const Resource* r);
    static VkImageLayout TransferLayout(const Resource* r, bool dst);

    // vk_context_state.cpp: draw preparation
    bool PrepareDraw(bool indexed);
    bool PrepareDispatch();
    // The view a stage reads at the slot. Null too where its resource is an output of the same draw or dispatch
    // (Writes): the slot keeps the view, and the next work that does not write it reads it.
    View* InputView(Stage stage, u32 slot) const;
    // Whether the next draw, or for the compute stage the next dispatch, may write what the view shows.
    bool Writes(Stage stage, const View* view) const;
    // A target comes or goes: what the graphics stages read of its resource, and in which layout, follows.
    void TargetChanged(const View* target);
    // An image takes its share of a TransientHeap for an access. What the stages read of such images follows.
    void TakeMemory(Resource* resource, VkPipelineStageFlags2 stages, VkAccessFlags2 access);
    bool ReadTooLate(const Resource* resource) const;
    // An image whose bytes another one holds: nothing of it can be read.
    bool Homeless(Resource* resource) const;
    // An image of a TransientHeap is used in a pass that the plan of its memory does not know of.
    void TellUnplanned(Resource* resource) const;
    // SetFramePass (vk_api.h): a bit, none between two frames.
    u32 framePass = 0;
    const char* framePassName = nullptr;
    void IndirectCount(bool indexed, gvk::Buffer* args, u32 offset, u32 maxCount, gvk::Buffer* count, u32 countOffset);
    void IndexedRanges(const DrawRange* ranges, u32 count);
    void ReleaseBindings();

    // ---- what the bindings hold ----
    // Draws bind the same few objects over and over, from several threads at once. A context references an object as it
    // binds it for the first time and lets go of all of them together: as its bindings go, and the immediate one, whose
    // bindings stay from frame to frame, at every submission of what is no longer bound.
    template <class T>
    void Hold(T* object)
    {
        u32& in = static_cast<DeviceChild<T>*>(object)->heldIn[Mark()];
        if (in == m_holding)
            return;
        held.push_back(object);
        object->AddRef();
        in = m_holding;
    }
    // Puts an object into a slot that is held. False: it was there.
    template <class T>
    bool Bind(T*& slot, T* object)
    {
        if (slot == object)
            return false;
        if (object)
            Hold(object);
        slot = object;
        return true;
    }
    void RenewHolds();
    std::vector<gvk::Object*> held;

    // ---- Direct3D 11-level state ----
    gvk::Program* program = nullptr;                 // held: its shaders are the graphics stages'
    gvk::ComputeShader* computeShader = nullptr;     // AddRef'd
    StageBindings stages[kStageCount];
    gvk::InputLayout* inputLayout = nullptr; // held
    gvk::PrimitiveTopology topology = gvk::PRIMITIVE_TOPOLOGY_UNDEFINED;
    struct VertexBufferBinding
    {
        gvk::Buffer* buffer = nullptr; // held
        u32 stride = 0;
        u32 offset = 0;
    } vbs[kMaxVBs];
    u32 boundVBs = 0;                   // the slots with a buffer
    u32 movingVBs = 0;                  // of these, the ones whose buffer is dynamic
    gvk::Buffer* indexBuffer = nullptr; // held
    gvk::Format indexFormat = gvk::FORMAT_R16_UINT;
    u32 indexOffset = 0;
    gvk::BlendState* blendState = nullptr;        // held
    float blendFactor[4]{1, 1, 1, 1};
    u32 sampleMask = 0xffffffff;
    gvk::DepthStencilState* depthState = nullptr; // held
    u32 stencilRef = 0;
    gvk::RasterizerState* rasterState = nullptr;  // held
    gvk::Viewport viewports[kMaxViewports]{};
    u32 numViewports = 0;
    gvk::Rect scissors[kMaxViewports]{};
    u32 numScissors = 0;
    gvk::RenderTargetView* rtvs[kMaxRTVs]{};       // AddRef'd
    u32 numRTVs = 0;
    gvk::DepthStencilView* dsv = nullptr;          // AddRef'd
    gvk::UnorderedAccessView* csUavs[kMaxUAVs]{};  // AddRef'd
    // The open pass's shading rate.
    u32 shadingRate = 0;                           // gvk::ShadingRate value
    bool shadingRateImage = false;
    u32 rateCombiner = 0;                          // gvk::ShadingRateCombiner of the image
    gvk::Resource* rateImage = nullptr;            // AddRef'd
    // The rate the last pass began with (the image AddRef'd): a pass that begins with it again changes nothing.
    gvk::PassRate begunRate;
    void SetPassRate(const gvk::PassRate& rate);
    // What the open pass asks of its attachments: the load operations no rendering carried out yet (the first
    // begin takes them) and the planes it does not keep.
    struct PassOps
    {
        u32 colorClear = 0;                         // a bit per colour attachment
        u32 colorDiscard = 0;
        VkClearValue color[kMaxRTVs]{};
        VkImageAspectFlags depthClear = 0;
        VkImageAspectFlags depthDiscard = 0;
        VkClearValue depth{};
        u32 colorDontStore = 0;
        VkImageAspectFlags depthDontStore = 0;
        bool LoadsPending() const { return colorClear || colorDiscard || depthClear || depthDiscard; }
    } pass;
    // Carries out the open pass's clears no rendering took: in the rendering of its attachments when one is open,
    // else on their own.
    void FlushPassLoads();
    // The clears of a pass that ended before a rendering took them. The pass that names their views next begins
    // with them (a clear and its draws set up as two changes of the targets); anything else that records carries
    // them out first, on their own.
    struct KeptClear
    {
        gvk::Object* iface = nullptr; // AddRef'd: keeps `view` alive
        View* view = nullptr;
        VkImageAspectFlags aspects = 0;
        VkClearValue value{};
    };
    KeptClear keptClears[kMaxRTVs + 1];
    u32 keptCount = 0;
    void KeepClear(gvk::Object* iface, View* view, VkImageAspectFlags aspects, const VkClearValue& value);
    void KeepPassLoads();
    void TakeKeptClears();
    void FlushKeptClears();
    void DropKeptClears();
    u8 computePush[kRtPushConstantBytes]{};         // SetComputePushConstants
    u32 computePushSize = 0;

    // ---- applied Vulkan state (what the open command buffer has) ----
    struct Applied
    {
        VkPipeline pipeline = VK_NULL_HANDLE;
        const PipelineLayout* layout = nullptr;     // of the bound graphics pipeline
        bool pipelineDirty = true;                  // pipeline-relevant Direct3D 11 state changed since the lookup
        GraphicsPipelineDesc desc;                  // what the bound graphics pipeline was looked up by
        u64 descContent = 0;                        // and the content of its objects (an address may come back)
        u64 pipelineGeneration = 0;
        VkPipeline computePipeline = VK_NULL_HANDLE;
        const PipelineLayout* computeLayout = nullptr;
        VkDescriptorSet sets[kGraphicsStages]{};    // bound graphics sets
        bool setsBound = false;                     // the sets above are bound with `layout`
        VkDescriptorSet sharedSet = VK_NULL_HANDLE; // the shared set and the ranges of its blocks
        gvk::Constants shared[kSharedBlockCount]{};
        bool sharedBound = false;
        bool sharedDirty = true;                    // a stage got another shader or range since they were compared
        bool bindlessBound = false;                 // and the device's bindless set
        VkDescriptorSet computeSet = VK_NULL_HANDLE;
        bool computeSetBound = false;
        bool computeBindlessBound = false;          // the device's bindless set with computeLayout
        bool computePushDirty = true;               // computePush not yet pushed with computeLayout
        bool vbDirty = true;
        VkBuffer vbBuffers[kMaxVBs]{};
        VkDeviceSize vbOffsets[kMaxVBs]{};
        bool ibDirty = true;
        VkBuffer ibBuffer = VK_NULL_HANDLE;
        VkDeviceSize ibOffset = 0;
        // Dynamic state groups.
        bool viewportDirty = true;
        bool rasterDirty = true;
        bool depthDirty = true;
        bool stencilRefDirty = true;
        bool blendFactorDirty = true;
        bool blendDirty = true;
        bool multisampleDirty = true;
        bool topologyDirty = true;
        bool vertexInputDirty = true;
        bool rateDirty = true;
        VkExtent2D rateSize{};                      // what the command buffer's rate was set to last
        VkFragmentShadingRateCombinerOpKHR rateImageOp = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
        u64 vertexInputKey = 0;
        VkPrimitiveTopology vkTopology = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
        bool restart = false;
        u32 patchPoints = 0;
        // Hazards: targets or GPU writes changed since the last draw's requirements were met, so all of them are asked
        // again. Another resource or shader bound since asks for what is new alone.
        bool hazardsDirty = true;
        bool readsDirty = true;
    } applied;

    // ---- recording ----
    DescriptorAllocator descriptors;
    UploadAllocator upload;
    bool holdsFrame = false; // Device::HoldFrame, until the list ends (FinishCommandList)
    DynamicHeap* dynamicHeap = nullptr; // orphaned (not deleted) with the context while versions remain
    StateTracker tracker;
    std::vector<VkImageMemoryBarrier2> imageBarriers;
    VkMemoryBarrier2 memoryBarrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    bool memoryBarrierPending = false;
    std::vector<Query*> endedQueries;           // immediate: queries ended in buffers not yet submitted (AddRef'd)
    std::vector<Query*> activeQueries;          // immediate: counters between Begin and End (AddRef'd)
    std::vector<QueryPoolSet::Slot> listStatistics; // deferred: the statistics of the list's renderings so far
    QueryPoolSet::Slot openStatistics;          // deferred: those of the open rendering
    std::vector<Resource*> pendingReadback;     // staging copies recorded and not submitted (AddRef'd)
    std::vector<Resource*> writtenBuffers;      // deferred: GPU-written buffers of the list
    struct TextureMap
    {
        Resource* resource = nullptr;
        u32 subresource = 0;
        UploadAlloc alloc;
        u32 rowPitch = 0, depthPitch = 0;
    };
    std::vector<TextureMap> textureMaps;
    // The recording half of an update whose data the caller already put into upload memory.
    void UploadBuffer(Resource* d, VkDeviceSize from, VkDeviceSize size, const UploadAlloc& staging);
    void UploadImage(Resource* d, const ImageUpload& upload);
    void UploadMappedTexture(Resource* r, u32 subresource, const UploadAlloc& alloc);
    // A new version of a dynamic buffer that the caller allocated; the old one is retired by
    // FlushRetired (batched).
    void SetVersion(Resource* r, const UploadAlloc& alloc, DynamicHeap* heap);
    void FlushRetired();
    std::vector<std::pair<DynamicHeap*, UploadAlloc>> retiring;
    // A deferred context that records while the writer is ahead of the recording thread.
    bool Ahead() const;
    // A deferred context made a version of `r` in place of `old`: its list carries what follows from it.
    void NoteRename(Resource* r, const DynamicVersion& old);
    // The versions the open list made and replaced, handed to the list (FinishCommandList).
    void HarvestVersions(std::vector<CommandList::Rename>& renames,
        std::vector<std::pair<DynamicHeap*, UploadAlloc>>& retired);
    std::vector<Resource*> renamed;                                    // AddRef'd, renamed ahead in the open list
    std::vector<std::pair<DynamicHeap*, UploadAlloc>> listRetired;     // versions the open list replaced
    u64 listSerial = 0;
    struct SavedSection
    {
        gvk::ComputeShader* shader = nullptr;
        gvk::Constants constants;
        u32 srvCount = 0, uavCount = 0;
        std::array<gvk::ShaderResourceView*, kMaxSRVs> srvs{};
        std::array<gvk::UnorderedAccessView*, kMaxUAVs> uavs{};
        std::array<gvk::SamplerState*, 4> samplers{};
    };
    std::vector<SavedSection> sections;
    // Draws and dispatches recorded since the last submission.
    u32 workSinceSubmit = 0;
    // Immediate: recorded or queued work that no submission carried yet.
    bool Unsubmitted();
    // SaveComputeSection / RestoreComputeSection (vk_api.h).
    void SaveSection(u32 srvs, u32 uavs);
    void RestoreSection();
    // The engine's scopes on the recording thread (the writer's gvk::UserDefinedAnnotation).
    void PushLabel(const char* name);
    void PopLabel();
    // Descriptor sets by content, across frames: the same bindings reuse the set (no allocation, no write).
    SetCache<VkDescriptorSet, const SetLayout*, DescriptorData> writtenSets;
    bool BindShared(const PipelineLayout* layout);
    // Graphics pipelines by content hash, direct-mapped: the device's cache takes a lock per lookup.
    struct PipelineSlot
    {
        u64 hash = 0;
        u64 generation = 0;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    PipelineSlot pipelineSlots[256];
    VkPipeline GraphicsPipeline(const GraphicsPipelineDesc& d);
    // The engine's open scopes (gvk::UserDefinedAnnotation), the outermost first. Deeper ones are counted only.
    struct OpenScope
    {
        const char* name;
        u32 number; // in Device::trail, 0 without one
        bool begun; // its beginning is in a command buffer
    };
    class Labels;
    Labels* annotation = nullptr;
    static constexpr u32 kOpenScopes = 32;
    std::array<OpenScope, kOpenScopes> openScopes{};
    u32 openScopeCount = 0;
    void Stat(u32 stat, u64 amount = 1);
    struct Queued
    {
        VkCommandBuffer buffer = VK_NULL_HANDLE;
        Context* owner = nullptr; // AddRef'd unless it is this context: gets the buffer back
    };

private:
    bool m_deferred;
    u32 m_index;
    u32 m_holding = 1; // counts the holdings, see Hold
    std::vector<gvk::Object*> m_letGo;
    VkCommandBuffer m_cmd = VK_NULL_HANDLE;
    bool m_rendering = false;
    struct RenderingKey
    {
        VkImageView color[kMaxRTVs]{};
        VkImageView depth = VK_NULL_HANDLE;
        VkImageView rate = VK_NULL_HANDLE;
        u32 colorCount = 0;
        u32 width = 0, height = 0, layers = 1;
        u32 dsvFlags = 0;
        bool operator==(const RenderingKey& o) const;
    } m_renderingKey;
    bool m_targetsDirty = true; // RTVs/DSV changed since the rendering began
    RenderingKey CurrentTargets();
    VkImageView RateView(Resource* r);
    u64 m_initWaited = 0, m_initGraphicsWaited = 0; // creation-time submissions the queue already waits for
    // Command buffers: one pool per context; a buffer is reused once the submission that carried it completed.
    VkCommandPool m_pool = VK_NULL_HANDLE;
    std::mutex m_poolLock; // m_free only: ReturnBuffers comes from the immediate context's thread
    std::vector<std::pair<VkCommandBuffer, u64>> m_free;
    std::vector<Queued> m_queued; // immediate: buffers waiting for the next submission, in order
    std::mutex m_queuedLock;
    VkCommandBuffer CloseOwn();
    VkCommandBuffer BeginBuffer(); // a free buffer of the pool, begun
    void ProbeSubmit(std::vector<VkCommandBufferSubmitInfo>& buffers, u64 value, bool present,
        std::vector<VkCommandBuffer>& probeBuffers);
    void ReadProbes();
    void OpenCmd();
    // Queries open across a rendering instance: ended in it, continued in the next (parts).
    void SuspendQueries();
    void ResumeQueries();
    bool m_queriesSuspended = false;
    friend class Device;
    friend class SwapChain;
    friend struct ContextAccess;
};

// ============================================================================================
// Device (vk_device.cpp)
// ============================================================================================

class Device final : public gvk::Device
{
public:
    u32 AddRef() override;
    u32 Release() override;

    gvk::Result CreateBuffer(const gvk::BufferDesc* desc, const gvk::SubresourceData* data, gvk::Buffer** buffer) override;
    gvk::Result CreateTexture1D(const gvk::Texture1DDesc* desc, const gvk::SubresourceData* data, gvk::Texture1D** texture) override;
    gvk::Result CreateTexture2D(const gvk::Texture2DDesc* desc, const gvk::SubresourceData* data, gvk::Texture2D** texture) override;
    gvk::Result CreateTexture3D(const gvk::Texture3DDesc* desc, const gvk::SubresourceData* data, gvk::Texture3D** texture) override;
    gvk::Result CreateShaderResourceView(gvk::Resource* resource, const gvk::ShaderResourceViewDesc* desc, gvk::ShaderResourceView** view) override;
    gvk::Result CreateUnorderedAccessView(gvk::Resource* resource, const gvk::UnorderedAccessViewDesc* desc, gvk::UnorderedAccessView** view) override;
    gvk::Result CreateRenderTargetView(gvk::Resource* resource, const gvk::RenderTargetViewDesc* desc, gvk::RenderTargetView** view) override;
    gvk::Result CreateDepthStencilView(gvk::Resource* resource, const gvk::DepthStencilViewDesc* desc, gvk::DepthStencilView** view) override;
    gvk::Result CreateInputLayout(const gvk::InputElementDesc* elements, u32 count, const void* bytecode, size_t size, gvk::InputLayout** layout) override;
    gvk::Result CreateVertexShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::VertexShader** shader) override;
    gvk::Result CreateGeometryShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::GeometryShader** shader) override;
    gvk::Result CreatePixelShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::PixelShader** shader) override;
    gvk::Result CreateHullShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::HullShader** shader) override;
    gvk::Result CreateDomainShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::DomainShader** shader) override;
    gvk::Result CreateComputeShader(const void* bytecode, size_t size, gvk::ClassLinkage* linkage, gvk::ComputeShader** shader) override;
    gvk::Result CreateProgram(const gvk::ProgramDesc& desc, gvk::Program** program) override;
    gvk::Result CreateBlendState(const gvk::BlendDesc* desc, gvk::BlendState** state) override;
    gvk::Result CreateDepthStencilState(const gvk::DepthStencilDesc* desc, gvk::DepthStencilState** state) override;
    gvk::Result CreateRasterizerState(const gvk::RasterizerDesc* desc, gvk::RasterizerState** state) override;
    gvk::Result CreateSamplerState(const gvk::SamplerDesc* desc, gvk::SamplerState** state) override;
    gvk::Result CreateQuery(const gvk::QueryDesc* desc, gvk::Query** query) override;
    gvk::Result CreateDeferredContext(u32 flags, gvk::Context** context) override;
    gvk::Result CheckFormatSupport(gvk::Format format, u32* support) override;
    gvk::FeatureLevel GetFeatureLevel() { return gvk::FEATURE_LEVEL_11_1; }
    gvk::Result GetDeviceRemovedReason() override;
    void GetImmediateContext(gvk::Context** context);

    // ---- internal ----
    static Device* From(gvk::Device* device) { return static_cast<Device*>(device); }
    gvk::Result Init(const DeviceCreateInfo& info);
    void Shutdown();

    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice vk = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceLimits limits{};
    DynamicShares dynamicShares{};
    SharedLayouts sharedLayouts;
    NativeCaps caps;
    u32 disabledFeatures = 0;
    // Queues: graphics (also presents), async compute, transfer. Families may coincide.
    u32 graphicsFamily = 0, computeFamily = ~0u, transferFamily = ~0u;
    VkQueue graphicsQueue = VK_NULL_HANDLE, computeQueue = VK_NULL_HANDLE, transferQueue = VK_NULL_HANDLE;
    u32 presentFamily = 0, presentQueueIndex = 0, presentQueueCount = 0; // the queues for an SDK's presenter
    VkQueue loadingQueue = VK_NULL_HANDLE; // the loading screen's presenter's, when the family had one to spare
    bool loadingShared = false;            // the loading screen's presenter shares this device
    // Held by the loading screen's presenter around every use of its queue and by the game's thread around a swap
    // chain's creation and destruction, where an SDK's proxy or the driver may wait for the whole device. Both take
    // it answering their windows (LockPumping); the presenter waits for nothing but its own queue's work under it. An
    // SDK's own waits are the layer's (SdkWaitFunction) and never take it: such a wait may last until the game goes
    // on. Recursive, as the game's thread holds it across an SDK's code.
    std::recursive_mutex quietLock;
    // How many swap chain changes are under way on the game's thread: the presenter does not take quietLock while
    // one is, also when the change went on without the lock.
    std::atomic<int> quietChanging{ 0 };
    std::mutex graphicsQueueLock; // the immediate context, the init uploader (no transfer queue) and present
    std::mutex transferQueueLock;
    std::mutex computeQueueLock;
    bool surfaceMaintenance = false, swapchainMaintenance = false, mutableSwapchain = false;
    VkPhysicalDeviceFragmentShadingRatePropertiesKHR shadingRateProperties{};
    Timeline timeline;            // the graphics queue's submissions
    // Submits and presents off the game thread.
    SubmitFifo submitter;
    SubmitJob submitJob; // the game thread's own: its vector keeps its capacity
    std::atomic<bool> submitWanted{true};
    void SetSubmitThread(bool enabled);
    void RunSubmitJob(SubmitJob& job);
    DeferredReleaser releaser;
    MemoryAllocator memory;
    UploadPool frameMemory;
    InitUploader init;             // creation-time data: the transfer queue where there is one
    InitUploader initGraphics;     // what a transfer queue cannot do (clears, depth uploads); unused without one
    InitUploader& GraphicsInit() { return transferQueue ? initGraphics : init; }
    DynamicHeap* creationHeap = nullptr; // first versions of dynamic buffers created with data
    LayoutCache layouts;
    NullResources nulls;
    PipelineCache pipelines;
    QueryPoolSet queryPools;
    // The RT lane (vk_raytracing.cpp): the bindless set (one index space for its texture and buffer arrays) and its
    // free ranges; a freed range comes back after the frames in flight.
    struct Bindless
    {
        VkDescriptorSetLayout layout = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
        u32 capacity = 0;
        std::mutex lock;
        std::vector<std::pair<u32, u32>> free; // (first, count) sorted by first, coalesced
    } bindless;
    bool InitBindless();
    void ShutdownBindless();
    VkDeviceSize scratchAlignment = 256; // minAccelerationStructureScratchOffsetAlignment, at least 256
    // TextureWriteGeneration (vk_api.h).
    std::atomic<u64> textureWrites{1};
    void TextureWritten() { textureWrites.fetch_add(1, std::memory_order_relaxed); }
    // Device features enabled (decide paths).
    bool eds3Blend = false, eds3Polygon = false, eds3SampleMask = false, eds3AlphaToCoverage = false,
         eds3DepthClamp = false, eds3DepthClip = false;
    bool vertexInputDynamic = false;
    bool nullDescriptor = false;
    bool codeInStages = false; // VK_KHR_maintenance5: a pipeline's stage takes its code without a module
    bool pushDescriptors = false;
    bool depthClipEnable = false; // VK_EXT_depth_clip_enable (pipeline-static path)
    bool debugUtils = false;
    bool labels = false;          // debug labels of the engine's annotation scopes (-vkdebug / capture tools)
    bool deviceFault = false;     // VK_EXT_device_fault: the driver's account of a lost device
    bool bufferMarkers = false;   // VK_AMD_buffer_marker: the scopes the card passes
    bool customBorderColor = false;
    // Shader capabilities the device enabled (MissingAbilities refuses modules that need more).
    struct ShaderFeatures
    {
        bool geometry = false, tessellation = false, float16 = false, float64 = false, int64 = false,
             int64Atomics = false, int16 = false, int8 = false, clipDistance = false, cullDistance = false,
             cubeArray = false, sampleRate = false, minLod = false, storageExtended = false, geometryStreams = false,
             readWithoutFormat = false, writeWithoutFormat = false, multiViewport = false, outputLayer = false,
             outputViewport = false, drawParameters = false, rayQuery = false, stencilExport = false,
             viewportLayer = false, fullyCovered = false, interlock = false;
    } shaderFeatures;
    bool memoryPriority = false;  // VK_EXT_memory_priority (+ pageable device local memory)
    bool cubeArray = false;
    bool depthBiasClamp = false;
    bool pipelineStatistics = false;
    // The last frame a statistics query began in: the lists recorded around it count their renderings too.
    std::atomic<u64> statisticsFrame{0};
    bool CountsStatistics() const
    {
        const u64 last = statisticsFrame.load(std::memory_order_relaxed);
        return last && frame.load(std::memory_order_relaxed) <= last + 2;
    }
    VkDescriptorPool emptyPool = VK_NULL_HANDLE;
    VkDescriptorSet emptySet = VK_NULL_HANDLE; // fills the set slots of stages without a shader
    bool patchControlPointsDynamic = false;
    bool topologyUnrestricted = false; // EDS3: the exact topology class may change without a new pipeline
    // -vkstats counters.
    enum Stat : u32
    {
        StatDraws, StatDispatches, StatPipelines, StatPipelineBinds, StatSets, StatOffsetsOnly, StatBarriers,
        StatBarrierBatches, StatRenderings, StatSubmits, StatMaps, StatPools, StatLayoutChanges, StatDepthLayoutChanges,
        StatInitFlushes, StatInitKB, StatInitWaits, StatQueryNotReady, StatQuerySubmits, StatMapSubmits, StatMapWaits,
        StatFrameWaitUs, StatOwnClears,
        StatCount
    };
    static constexpr u32 kStatsFrames = 300;
    bool stats = false;
    // Destroys what a descriptor set may name, once no set found by its contents can name it (descriptor_sets.h). The
    // card must be done with it; its memory goes back at once.
    template <class Handle>
    void DestroyLate(Handle handle)
    {
        lateHandles.Put(handle, frame.load(std::memory_order_acquire));
    }
    LateHandles lateHandles;
    std::atomic<u64> statCounters[StatCount]{};
    void Count(Stat stat, u64 amount = 1)
    {
        if (stats)
            statCounters[stat].fetch_add(amount, std::memory_order_relaxed);
    }
    // -vkstats: the same counters per innermost engine scope (PIX event) they were counted in.
    std::mutex scopeLock;
    std::unordered_map<std::string_view, std::array<u64, StatCount>> scopeStats; // by names that live as long as the program
    void CountScope(const char* scope, Stat stat, u64 amount)
    {
        std::lock_guard lock(scopeLock);
        scopeStats[scope][stat] += amount;
    }
    // -vkstats: a timestamp before and after every submission of the immediate context, read once it finished: the
    // GPU's working time per frame and the idle gaps between submissions, by their place in the frame.
    struct SubmitProbes
    {
        static constexpr u32 kPairs = 256;
        static constexpr u32 kPlaces = 8; // the last one: the present copy
        struct Pending
        {
            u64 value;
            u32 pair, place;
        };
        VkQueryPool pool = VK_NULL_HANDLE;
        u32 next = 0, place = 0;
        std::vector<Pending> pending; // in submission order
        u64 lastEnd = 0;              // ticks
        u64 busyNs = 0, idleNs[kPlaces]{}, gapsOver100us[kPlaces]{}, maxGapNs = 0;
    } probes;
    Context* immediate = nullptr;
    std::atomic<u64> listSerials{1};
    // The recording thread and the immediate context the engine holds while it runs (both null without it).
    CommandStream* stream = nullptr;
    FrontContext* front = nullptr;
    // The frame the calling thread's allocations are used in: the writer's frame (vk_stream.h) on any thread
    // but the recording one while the recording thread runs.
    u64 RecordFrame() const;
    // A list uses memory of the frame it is recorded in: from its first use to the list's end no frame ends but at a
    // present. A frame ends for want of memory under the lock, and only when nobody holds it.
    std::mutex frameLock;
    std::atomic<u32> frameHolds{0};
    void HoldFrame()
    {
        std::lock_guard lock(frameLock);
        frameHolds.fetch_add(1, std::memory_order_relaxed);
    }
    void LetFrameGo() { frameHolds.fetch_sub(1, std::memory_order_release); }
    // The stream when the caller writes ahead of the recording thread (null on that thread or without one).
    CommandStream* Ahead() const;
    // A DeviceChild whose last reference went: destroyed now, or after the commands written before.
    void Bury(void* object, void (*destroy)(void*));

    // State object caches.
    std::mutex stateLock;
    ByHash<BlendState*> blendStates;
    ByHash<DepthStencilState*> depthStates;
    ByHash<RasterizerState*> rasterStates;
    ByHash<SamplerState*> samplerStates;
    std::atomic<u32> nextSamplerId{1};
    std::atomic<u64> nextObjectId{1};

    // Frames: `frame` increments at every Present (EndFrame). Pages and pools are tagged with it; EndFrame
    // hands the timeline value of the frame's last submission to the pools and waits until frame -
    // kFramesInFlight completed.
    std::atomic<u64> frame{1};
    u64 frameValues[kFramesInFlight]{};
    // early: without a present, for want of memory. What was written for a draw still to come stays for the next frame.
    void EndFrame(u64 lastValue, bool early = false);
    void WaitIdle();
    // The result of a call that may meet a lost device. The first to meet it writes the account of it into the log; the
    // others wait for that.
    void ReportLost(VkResult result);
    // Waits until the GPU passed `value`; false when it did not (the device is lost, or hangs for ten seconds: the first
    // such wait tells where the card stands).
    bool WaitFor(Timeline& line, u64 value);
    std::atomic<bool> lost{false};
    // The engine's scopes as the card passes them (vk_diagnostics.cpp).
    xraccount::ScopeTrail trail;
    Buffer* trailMarks = nullptr;
    void OpenTrail();
    void CloseTrail();

    DeviceCreateInfo createInfo;

    // Debug names (VK_EXT_debug_utils, only with -vkdebug).
    void Name(VkObjectType type, u64 handle, const char* name);

    // Every resource with video memory of its own, for the census of what holds the memory (vk_native.cpp).
    std::mutex censusLock;
    phmap::flat_hash_set<Resource*> census;
    void Counted(Resource& r);
    void Uncounted(Resource& r);
    std::vector<TransientHeap*> transientHeaps; // under censusLock
    // For the account of a fault (vk_diagnostics.cpp), under censusLock as well: the pages and blocks the processor writes
    // for the card, and the buffers given back last.
    struct HostBuffer
    {
        VkBuffer buffer;
        u64 address, size;
    };
    static constexpr char kHostBufferName[] = "upload memory";
    std::vector<HostBuffer> hostBuffers;
    xraccount::GoneBuffers gone;
    void HostCounted(VkBuffer buffer, VkDeviceSize size);
    void HostUncounted(VkBuffer buffer);

private:
    // Where the card stands, what the driver says of the fault, and which buffers an address of it means.
    void TellScopes();
    void TellFault();
    void TellBuffersAt(u64 address, u64 precision);

    std::once_flag m_lossTold;
    std::atomic<bool> m_hangTold{false};
    std::atomic<u32> m_refs{1};
};

// ============================================================================================
// Swap chain (vk_swapchain.cpp)
// ============================================================================================

// While it lives, a chain destroyed stays, retired, for the next one to be made with (oldSwapchain): the window goes from
// one maker of chains to another at once, where a chain beside none takes the driver a fifth of a second.
class ChainHandover
{
public:
    explicit ChainHandover(bool open);
    ~ChainHandover();
    ChainHandover(const ChainHandover&) = delete;
    ChainHandover& operator=(const ChainHandover&) = delete;
};

class SwapChain final : public gvk::SwapChain
{
public:
    u32 AddRef() override;
    u32 Release() override;
    gvk::Result Present(u32 syncInterval, u32 flags) override;
    gvk::Result GetBuffer(u32 buffer, gvk::Texture2D** surface) override;
    gvk::Result GetDesc(gvk::SwapChainDesc* desc) override;
    gvk::Result ResizeBuffers(u32 count, u32 width, u32 height, gvk::Format format, u32 flags) override;
    gvk::Result ResizeTarget(const gvk::ModeDesc* params) override;
    gvk::Result GetDesc1(gvk::SwapChainDesc1* desc) override;

    // The only stage that waits for an acquired image: Present's copy of the back buffer into it.
    static constexpr VkPipelineStageFlags2 kAcquireStages = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    static gvk::Result Create(Device* device, void* window, const gvk::SwapChainDesc1& desc, SwapChain** out);
    // The submit thread's half of Present.
    void PresentFromThread(const SubmitJob& job);
    // The frame's end: on the recording thread when there is one.
    gvk::Result PresentNow(u32 syncInterval, u32 flags);
    Device* Owner() const { return m_device; }

private:
    SwapChain() = default;
    // A swapchain is externally synchronized: nothing touches it while the queued present runs.
    void AwaitPresent() const
    {
        if (m_presentPending.load(std::memory_order_acquire))
            m_device->submitter.Drain();
    }
    gvk::Result CreateNative(u32 syncInterval);
    friend bool SetAdaptiveVsync(gvk::SwapChain* chain, bool adaptive);
    friend void SetNextPresentId(gvk::SwapChain* chain, u64 id);
    friend void SetPresentMarker(gvk::SwapChain* chain, PresentMarker marker, void* token);
    friend void SetRefreshRate(gvk::SwapChain* chain, float hertz);
    friend bool CarriesOutput(gvk::SwapChain* chain);
    friend u32 SwapChainGeneration(gvk::SwapChain* chain);
    friend void SetLatencyMode(gvk::SwapChain* chain, bool on, bool boost);
    friend void LatencySleep(gvk::SwapChain* chain);
    friend void MarkLatency(gvk::SwapChain* chain, LatencyMarker marker, u64 frame);
    friend bool SetSwapChainProvider(gvk::SwapChain* chain, SwapChainProvider* provider);
    friend void EndSwapChain(gvk::SwapChain* chain);
    friend void AdoptSdk(gvk::SwapChain* chain, void (*handOver)(), void* (*deviceProc)(const char* name));
    // `last`: the chain's provider makes none after it.
    void DestroyNative(bool last = false);
    bool CreateSurface();
    gvk::Result CreateBackBuffer();
    bool Acquire();
    std::atomic<u32> m_refs{1};
    Device* m_device = nullptr;        // AddRef'd
    void* m_window = nullptr; // Platform::system_window
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_vkFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D m_extent{};
    VkPresentModeKHR m_mode = VK_PRESENT_MODE_FIFO_KHR;
    VkPresentModeKHR m_vsyncMode = VK_PRESENT_MODE_FIFO_KHR;   // vsync on: FIFO, FIFO_RELAXED when adaptive
    VkPresentModeKHR m_tearingMode = VK_PRESENT_MODE_FIFO_KHR; // vsync off
    bool m_adaptive = false;
    bool m_relaxedSupported = false;
    SwapChainProvider* m_provider = nullptr;      // what the next chain is made through (null: the driver)
    SwapChainProvider* m_chainProvider = nullptr; // what made the current one
    SwapChainProvider* m_openProvider = nullptr;  // was told its chain is not the last, and has none now
    bool m_switchModes = false;        // VK_EXT_swapchain_maintenance1: the mode changes per present
    bool m_mutable = false;
    bool m_minimized = false;
    u32 m_syncInterval = 1;
    gvk::SwapChainDesc1 m_desc{};
    std::vector<Texture2D*> m_buffers;  // the swap chain's images (state tracking of the copy into them)
    Texture2D* m_backBuffer = nullptr;   // what GetBuffer(0) hands out: the frame renders into it
    u32 m_current = 0;
    u32 m_presentCount = 0;
    u64 m_presentId = 0;
    u64 m_requestedPresentId = 0; // SetNextPresentId
    u64 m_chainFirstId = 1; // the first present id of the current VkSwapchainKHR
    xrpacing::PresentClock m_clock;
    std::atomic<float> m_refreshRate{};
    // Acquire semaphores rotate per frame; each image has the semaphore its present waits for.
    VkSemaphore m_acquire[kFramesInFlight + 1]{};
    u32 m_acquireIndex = 0;
    VkSemaphore m_pendingAcquire = VK_NULL_HANDLE;
    std::vector<VkSemaphore> m_renderDone;
    bool m_acquired = false;
    std::atomic<bool> m_outOfDate{false};
    std::atomic<bool> m_outputLost{false}; // CarriesOutput
    std::atomic<u32> m_generation{0}; // chains made so far
    std::atomic<bool> m_presentPending{false};
    // What the last Present that ran on the recording thread answered (the writer returns it a frame late).
    std::atomic<gvk::Result> m_lastResult{gvk::Result::Ok};
    PresentMarker m_marker = nullptr;
    void* m_markerToken = nullptr;
    // VK_NV_low_latency2: any thread tells the driver of its chain, which the recording thread may replace meanwhile.
    std::mutex m_latencyLock;
    VkSwapchainKHR m_latencyChain = VK_NULL_HANDLE; // null: a provider's, or the device has no such mode
    VkSemaphore m_latencyWake = VK_NULL_HANDLE;     // timeline, signalled by the driver
    u64 m_latencySleeps = 0;
};

// ============================================================================================
// DeviceChild (inline: every implementation file instantiates it)
// ============================================================================================

template <class Iface>
u32 DeviceChild<Iface>::AddRef()
{
    return m_refs.fetch_add(1, std::memory_order_relaxed) + 1;
}

template <class Iface>
u32 DeviceChild<Iface>::Release()
{
    const u32 refs = m_refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (refs == 0)
    {
        m_burials.fetch_add(1, std::memory_order_relaxed);
        m_device->Bury(this, &DestroyThunk);
    }
    return refs;
}

template <class Iface>
void DeviceChild<Iface>::SetDebugName(const char* name)
{
    if (name && *name)
        OnDebugName(name);
}
} // namespace gvk::impl

#include "vk_stream.h"

namespace gvk::impl
{
inline u64 Device::RecordFrame() const
{
    return stream && !stream->OnRecordingThread() ? stream->Frame() : frame.load(std::memory_order_acquire);
}

inline bool Context::Ahead() const
{
    return m_deferred && m_device->stream;
}

inline CommandStream* Device::Ahead() const
{
    CommandStream* st = stream;
    return st && !st->OnRecordingThread() ? st : nullptr;
}

// A context of this layer as the engine holds it: the writer of the recording thread, or a Context.
struct ContextRef
{
    Device* device = nullptr;
    Context* direct = nullptr;
    FrontContext* front = nullptr;
};
ContextRef ResolveContext(gvk::Context* context);
// The device whose writer of the recording thread context is (null for any other context).
Device* FrontOwner(gvk::Context* context);
} // namespace gvk::impl
