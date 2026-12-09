// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The Direct3D 11-path extensions of vk_api.h: indirect draws with a GPU count, mesh draws, variable rate
// shading and the UAV overlap hint. Engine draws keep using the Direct3D 11 API; these change how they execute.
#include "vk_layer.h"

#include <chrono>

namespace gvk::impl
{
namespace
{
// The context a call works on at once: the recording thread catches up first when the engine writes ahead.
Context* ContextOf(gvk::Context* context)
{
    const ContextRef ref = ResolveContext(context);
    return ref.front ? ref.front->Synced() : ref.direct;
}

// A call that only records: a command of the stream when the engine writes ahead, else at once.
template <class F>
bool Record(gvk::Context* context, F&& f)
{
    const ContextRef ref = ResolveContext(context);
    if (ref.front && ref.device->Ahead())
    {
        ref.front->Stream()->Run([fn = std::forward<F>(f)](Context& c) mutable { fn(&c); });
        return true;
    }
    Context* c = ref.front ? ref.front->Target() : ref.direct;
    if (!c)
        return false;
    f(c);
    return true;
}

Device* DeviceOf(gvk::Context* context)
{
    return ResolveContext(context).device;
}
} // namespace

void DrawIndexedIndirectCount(gvk::Context* context, gvk::Buffer* args, UINT offset, UINT maxCount,
    gvk::Buffer* count, UINT countOffset)
{
    Record(context, [=](Context* c) { c->IndirectCount(true, args, offset, maxCount, count, countOffset); });
}

void DrawInstancedIndirectCount(gvk::Context* context, gvk::Buffer* args, UINT offset, UINT maxCount,
    gvk::Buffer* count, UINT countOffset)
{
    Record(context, [=](Context* c) { c->IndirectCount(false, args, offset, maxCount, count, countOffset); });
}

bool DispatchMesh(gvk::Context* context, UINT x, UINT y, UINT z)
{
    const ContextRef ref = ResolveContext(context);
    Device* d = ref.device;
    if (!d || !d->caps.meshShaders || !x || !y || !z || d->meshRefused.load(std::memory_order_relaxed))
        return false;
    const auto draw = [x, y, z](Context* c) {
        if (c->PrepareDraw(false, true))
        {
            g_vk.vkCmdDrawMeshTasksEXT(c->Cmd(), x, y, z);
            return true;
        }
        c->Owner()->meshRefused.store(true, std::memory_order_relaxed);
        return false;
    };
    // Written ahead, the refusal reaches the caller with its next call: one frame late.
    if (ref.front && d->Ahead())
    {
        ref.front->Stream()->Run([draw](Context& c) { draw(&c); });
        return true;
    }
    Context* c = ref.front ? ref.front->Target() : ref.direct;
    return c && draw(c);
}

bool WaitQuery(gvk::Context* context, gvk::Asynchronous* query, UINT timeoutMs)
{
    const ContextRef ref = ResolveContext(context);
    Device* dev = ref.device;
    if (!dev || !query || dev->lost)
        return false;
    auto* q = static_cast<Query*>(static_cast<gvk::Query*>(query));
    const auto start = std::chrono::steady_clock::now();
    if (ref.front)
    {
        if (!q->csEnded || q->csActive)
            return false;
        // The query's submission first: the recording thread may not have reached its End yet.
        if (q->csEndPosition > ref.front->Stream()->SubmittedThrough())
        {
            ref.front->RequestSubmit(q->csEndPosition);
            if (!ref.front->Stream()->WaitSubmitted(q->csEndPosition, timeoutMs))
                return false;
        }
    }
    else if (ref.direct)
    {
        if (q->value == ~0ull || q->active)
            return false;
        if (!q->value)
            ref.direct->Submit();
    }
    else
        return false;
    const u64 value = q->value;
    if (!value || value == ~0ull)
        return false;
    // One budget for both waits.
    const u64 spent = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    const u64 budget = u64(timeoutMs) * 1000000ull;
    return dev->timeline.Wait(dev->vk, value, budget > spent ? budget - spent : 0);
}

static void ApplyShadingRate(Context* c, UINT baseRate, UINT imageCombiner, gvk::Resource* rateImage);

void SetShadingRate(gvk::Context* context, UINT baseRate, UINT imageCombiner, gvk::Resource* rateImage)
{
    Device* d = DeviceOf(context);
    if (!d || !d->caps.shadingRate)
        return;
    Record(context, [=](Context* c) { ApplyShadingRate(c, baseRate, imageCombiner, rateImage); });
}

static void ApplyShadingRate(Context* c, UINT baseRate, UINT imageCombiner, gvk::Resource* rateImage)
{
    const bool useImage = imageCombiner != 0 && rateImage;
    if (c->shadingRate != baseRate || c->rateCombiner != imageCombiner)
    {
        c->shadingRate = baseRate;
        c->rateCombiner = imageCombiner;
        c->applied.rateDirty = true;
    }
    gvk::Resource* image = useImage ? rateImage : nullptr;
    if (c->shadingRateImage != useImage || c->rateImage != image)
    {
        if (image)
            image->AddRef();
        if (c->rateImage)
            c->rateImage->Release();
        c->rateImage = image;
        c->shadingRateImage = useImage && image;
        // The rate image is an attachment of the rendering: a new one begins a new rendering.
        c->MarkTargetsDirty();
        c->applied.rateDirty = true;
        c->applied.pipelineDirty = true;
        c->applied.hazardsDirty = true;
    }
}

void SaveComputeSection(gvk::Context* context, UINT srvs, UINT uavs)
{
    Record(context, [srvs, uavs](Context* c) { c->SaveSection(srvs, uavs); });
}

void RestoreComputeSection(gvk::Context* context)
{
    Record(context, [](Context* c) { c->RestoreSection(); });
}

void BeginUavOverlap(gvk::Context* context)
{
    Record(context, [](Context* c) { ++c->uavOverlap; });
}

void EndUavOverlap(gvk::Context* context)
{
    Record(context, [](Context* c) {
        if (!c->uavOverlap)
            return;
        if (--c->uavOverlap == 0)
        {
            // Direct3D 11 serialization again: the next UAV access waits for what the overlapped run wrote.
            c->applied.hazardsDirty = true;
            c->applied.computeHazardsDirty = true;
        }
    });
}

void UavBarrier(gvk::Context* context, gvk::Resource* /*resource*/)
{
    Record(context, [](Context* c) {
        // Folded into the merged memory barrier the next draw or dispatch flushes.
        c->memoryBarrier.srcStageMask |= VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        c->memoryBarrier.srcAccessMask |= VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        c->memoryBarrier.dstStageMask |= VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        c->memoryBarrier.dstAccessMask |= VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
            VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        c->memoryBarrierPending = true;
        c->applied.hazardsDirty = true;
        c->applied.computeHazardsDirty = true;
    });
}

bool GetNativeDevice(gvk::Device* device, NativeDeviceInfo& out, void** getDeviceProcAddr)
{
    out = {};
    if (!IsLayerDevice(device))
        return false;
    const Device* d = static_cast<const Device*>(device);
    out.instance = d->instance;
    out.physicalDevice = d->physical;
    out.device = d->vk;
    out.graphicsFamily = d->graphicsFamily;
    out.computeFamily = d->computeFamily != ~0u ? d->computeFamily : d->graphicsFamily;
    out.presentQueueIndex = d->presentQueueIndex;
    out.presentQueueCount = d->presentQueueCount;
    if (getDeviceProcAddr)
        *getDeviceProcAddr = reinterpret_cast<void*>(g_vk.vkGetDeviceProcAddr);
    return true;
}

int SubmitToQueue(gvk::Device* device, Queue queue, UINT count, const void* submits, void* fence)
{
    if (!IsLayerDevice(device))
        return VK_ERROR_INITIALIZATION_FAILED;
    Device* d = Device::From(device);
    const bool compute = queue == Queue::Compute && d->computeQueue;
    // What was submitted before reaches the queue first.
    d->submitter.Drain();
    std::lock_guard lock(compute ? d->computeQueueLock : d->graphicsQueueLock);
    const VkResult result = g_vk.vkQueueSubmit(compute ? d->computeQueue : d->graphicsQueue, count,
        static_cast<const VkSubmitInfo*>(submits), static_cast<VkFence>(fence));
    if (result == VK_ERROR_DEVICE_LOST)
        d->ReportLost(result);
    return result;
}

void* NativeQueue(gvk::Device* device, Queue queue)
{
    if (!IsLayerDevice(device))
        return nullptr;
    const Device* d = Device::From(device);
    return queue == Queue::Compute && d->computeQueue ? d->computeQueue : d->graphicsQueue;
}

bool PrepareNativeImage(gvk::Context* context, gvk::Resource* resource, bool write, NativeImage& out)
{
    out = {};
    Context* c = ContextOf(context);
    Resource* r = resource ? Resource::From(resource) : nullptr;
    if (!c || c->IsDeferred() || !r || !r->IsImage() || !r->image || c->device()->lost)
        return false;
    // Clears folded into later load operations land now: none may follow the SDK's write.
    c->EndRendering();
    c->FlushPendingClears(nullptr);
    const VkImageLayout layout = write ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const VkAccessFlags2 access = write ? VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT :
                                          VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    c->RequireImageAll(r, layout, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, access);

    if (!r->nativeView)
    {
        const bool depth = (r->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = r->image;
        info.viewType = r->imageInfo.imageType == VK_IMAGE_TYPE_3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        info.format = r->imageInfo.format;
        info.subresourceRange = {depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : r->aspect, 0, 1, 0, 1};
        if (g_vk.vkCreateImageView(c->device()->vk, &info, nullptr, &r->nativeView) != VK_SUCCESS)
        {
            r->nativeView = VK_NULL_HANDLE;
            return false;
        }
    }
    out.image = r->image;
    out.memory = r->memory.memory;
    out.view = r->nativeView;
    out.layout = UINT(layout);
    out.format = UINT(r->imageInfo.format);
    out.width = r->width;
    out.height = r->height;
    out.mipLevels = r->mipLevels;
    out.arrayLayers = r->imageInfo.arrayLayers;
    out.createFlags = UINT(r->imageInfo.flags);
    out.usage = UINT(r->imageInfo.usage);
    return true;
}

void* BeginNative(gvk::Context* context)
{
    Context* c = ContextOf(context);
    if (!c || c->IsDeferred() || c->device()->lost)
        return nullptr;
    const VkCommandBuffer cmd = c->Cmd();
    if (!cmd)
        return nullptr;
    c->EndRendering();
    c->FlushPendingClears(nullptr);
    c->FlushBarriers();
    return cmd;
}

void EndNative(gvk::Context* context)
{
    if (Context* c = ContextOf(context))
        c->InvalidateApplied();
}

void* PersistentData(gvk::Buffer* buffer)
{
    if (!buffer)
        return nullptr;
    if (!IsLayerDevice(static_cast<Buffer*>(buffer)->Owner()))
        return nullptr;
    Resource* r = Resource::From(buffer);
    return r->usage == gvk::USAGE_STAGING && (r->cpuAccess & gvk::CPU_ACCESS_WRITE) ? r->memory.cpu : nullptr;
}

bool QueryVideoMemory(gvk::Device* device, UINT64& budget, UINT64& usage)
{
    budget = usage = 0;
    if (!IsLayerDevice(device))
        return false;
    Device* d = Device::From(device);
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budgets{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    if (d->caps.memoryBudget)
        props.pNext = &budgets;
    g_vk.vkGetPhysicalDeviceMemoryProperties2(d->physical, &props);
    for (u32 i = 0; i < props.memoryProperties.memoryHeapCount; ++i)
    {
        if (!(props.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT))
            continue;
        budget += d->caps.memoryBudget ? budgets.heapBudget[i] : props.memoryProperties.memoryHeaps[i].size;
        usage += d->caps.memoryBudget ? budgets.heapUsage[i] : 0;
    }
    return budget != 0;
}

namespace
{
// The last figures NoteVideoMemory read: plain atomics, so a crashed process reads them with no lock and no call.
std::atomic<u64> s_memory[4]{}; // local budget, local usage, non-local budget, non-local usage
std::atomic<u32> s_memoryVendor{}, s_memoryDevice{};
std::atomic<u64> s_memoryNoted{}; // GetTickCount64 of the last reading, 0 before the first
} // namespace

void NoteVideoMemory(gvk::Device* device)
{
    if (!IsLayerDevice(device))
        return;
    // Once a second: the call asks the driver, and the figures only feed a report.
    const u64 now = GetTickCount64();
    const u64 noted = s_memoryNoted.load(std::memory_order_relaxed);
    if (noted && now - noted < 1000)
        return;
    Device* d = Device::From(device);
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budgets{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
    if (d->caps.memoryBudget)
        props.pNext = &budgets;
    g_vk.vkGetPhysicalDeviceMemoryProperties2(d->physical, &props);
    u64 figures[4]{};
    for (u32 i = 0; i < props.memoryProperties.memoryHeapCount; ++i)
    {
        const bool local = props.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
        figures[local ? 0 : 2] += d->caps.memoryBudget ? budgets.heapBudget[i] : props.memoryProperties.memoryHeaps[i].size;
        figures[local ? 1 : 3] += d->caps.memoryBudget ? budgets.heapUsage[i] : 0;
    }
    for (u32 i = 0; i < 4; ++i)
        s_memory[i].store(figures[i], std::memory_order_relaxed);
    s_memoryVendor.store(d->props.vendorID, std::memory_order_relaxed);
    s_memoryDevice.store(d->props.deviceID, std::memory_order_relaxed);
    s_memoryNoted.store(now, std::memory_order_release);
}

bool NotedVideoMemory(UINT vendorId, UINT deviceId, UINT64 figures[4])
{
    if (!s_memoryNoted.load(std::memory_order_acquire))
        return false;
    if (vendorId && (vendorId != s_memoryVendor.load(std::memory_order_relaxed) ||
            deviceId != s_memoryDevice.load(std::memory_order_relaxed)))
        return false;
    for (u32 i = 0; i < 4; ++i)
        figures[i] = s_memory[i].load(std::memory_order_relaxed);
    return true;
}
} // namespace gvk::impl
