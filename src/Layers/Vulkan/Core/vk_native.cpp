// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The Direct3D 11-path extensions of vk_api.h: indirect draws with a GPU count, mesh draws, variable rate
// shading and the UAV overlap hint. Engine draws keep using the Direct3D 11 API; these change how they execute.
#include "vk_layer.h"

#include <algorithm>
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

void DrawIndexedRanges(gvk::Context* context, const DrawRange* ranges, UINT count)
{
    struct Cmd final : StreamCommand
    {
        UINT count;
        DrawRange ranges[1];
        static void Exec(Context& c, StreamCommand* self)
        {
            const auto* cmd = static_cast<Cmd*>(self);
            c.IndexedRanges(cmd->ranges, cmd->count);
        }
    };
    static_assert(sizeof(Cmd) + kMaxDrawRanges * sizeof(DrawRange) <= CommandStream::kChunkBytes);
    if (!ranges || !count || count > kMaxDrawRanges)
        return;
    const ContextRef ref = ResolveContext(context);
    if (ref.front && ref.device->Ahead())
    {
        CommandStream* stream = ref.front->Stream();
        const size_t bytes = sizeof(Cmd) + size_t(count - 1) * sizeof(DrawRange);
        auto* cmd = new (stream->Reserve(bytes)) Cmd();
        cmd->run = &Cmd::Exec;
        cmd->count = count;
        std::memcpy(cmd->ranges, ranges, count * sizeof(DrawRange));
        stream->Commit(cmd, bytes);
    }
    else if (Context* c = ref.front ? ref.front->Target() : ref.direct)
        c->IndexedRanges(ranges, count);
}

bool DispatchMesh(gvk::Context* context, UINT x, UINT y, UINT z)
{
    const ContextRef ref = ResolveContext(context);
    Device* d = ref.device;
    if (!d || !d->caps.meshShaders || !x || !y || !z || d->meshRefused.load(std::memory_order_relaxed))
        return false;
    const auto draw = [x, y, z](Context* c) {
        if (c->MeshDirect(x, y, z))
            return true;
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

bool DispatchMeshIndirect(gvk::Context* context, gvk::Buffer* args, UINT offset)
{
    const ContextRef ref = ResolveContext(context);
    Device* d = ref.device;
    if (!d || !d->caps.meshShaders || !args || !g_vk.vkCmdDrawMeshTasksIndirectEXT || d->meshRefused.load(std::memory_order_relaxed))
        return false;
    const auto draw = [args, offset](Context* c) {
        if (c->MeshIndirect(args, offset))
            return true;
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
    const VkResult result = dev->timeline.Wait(dev->vk, value, budget > spent ? budget - spent : 0);
    if (result != VK_TIMEOUT)
        dev->ReportLost(result);
    return result == VK_SUCCESS;
}

UINT64 FrameTail(gvk::Device* device)
{
    const Device* dev = IsLayerDevice(device) ? Device::From(device) : nullptr;
    return dev && dev->stream ? UINT64(dev->stream->FrameTail().count()) : 0;
}

void SaveComputeSection(gvk::Context* context, UINT srvs, UINT uavs)
{
    Record(context, [srvs, uavs](Context* c) { c->SaveSection(srvs, uavs); });
}

void RestoreComputeSection(gvk::Context* context)
{
    Record(context, [](Context* c) { c->RestoreSection(); });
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
    c->FlushPassLoads();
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
    c->FlushPassLoads();
    c->FlushBarriers();
    return cmd;
}

void EndNative(gvk::Context* context)
{
    if (Context* c = ContextOf(context))
        c->InvalidateApplied();
}

bool RunNative(gvk::Context* immediate, std::function<void(gvk::Context*)> work)
{
    return Record(immediate, [work = std::move(work)](Context* c) { work(c); });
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

void Device::Counted(Resource& r)
{
    std::lock_guard lock(censusLock);
    census.insert(&r);
    r.counted = true;
}

void Device::Uncounted(Resource& r)
{
    std::lock_guard lock(censusLock);
    census.erase(&r);
    r.counted = false;
}

namespace
{
// The program and offset of the code that created an unnamed resource ("xrEngine.exe+0x1A2B3C", resolved offline with
// its symbols).
std::string CreatorOf(const void* address)
{
    HMODULE module = nullptr;
    if (!address || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCSTR>(address), &module))
        return "(unnamed)";
    char path[MAX_PATH]{};
    GetModuleFileNameA(module, path, MAX_PATH);
    const char* file = strrchr(path, '\\');
    char key[128];
    sprintf_s(key, "@%s+0x%llX", file ? file + 1 : path,
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module)));
    return key;
}
} // namespace

UINT64 StreamedEvacuation(gvk::Device* device)
{
    return IsLayerDevice(device) ? Device::From(device)->memory.StreamedEvacuation() : 0;
}

UINT64 StreamedEvacuationCandidate(gvk::Device* device, UINT64 minSlack)
{
    return IsLayerDevice(device) ? Device::From(device)->memory.StreamedEvacuationCandidate(minSlack) : 0;
}

bool StartStreamedEvacuation(gvk::Device* device, UINT64 block, const UINT64* sizes, UINT count)
{
    static_assert(sizeof(UINT64) == sizeof(u64));
    return IsLayerDevice(device) &&
        Device::From(device)->memory.StartStreamedEvacuation(block, reinterpret_cast<const u64*>(sizes), count);
}

UINT64 ResourceBlock(gvk::Resource* resource)
{
    const Resource* r = resource ? Resource::From(resource) : nullptr;
    return r && r->memory.block != ~0u ? u64(r->memory.memory) : 0;
}

UINT64 ResourceBytes(gvk::Resource* resource)
{
    const Resource* r = resource ? Resource::From(resource) : nullptr;
    return r ? r->memory.size : 0;
}

void LogMemoryCensus(gvk::Device* device)
{
    if (!IsLayerDevice(device))
        return;
    Device* d = Device::From(device);
    struct Row
    {
        std::string name;
        u64 size;
        u32 width, height, depth, mips, layers, samples, format, bind;
        bool buffer;
    };
    std::vector<Row> rows;
    {
        std::lock_guard lock(d->censusLock);
        rows.reserve(d->census.size());
        for (const Resource* r : d->census)
        {
            rows.push_back({*r->censusName ? std::string(r->censusName) : CreatorOf(r->creator), r->memory.size, r->width, r->height, r->depth, r->mipLevels, r->arraySize,
                r->samples, u32(r->format), r->bindFlags, r->IsBuffer()});
        }
    }
    constexpr double kMB = 1048576.0;
    constexpr UINT kTargetBinds = gvk::BIND_RENDER_TARGET | gvk::BIND_DEPTH_STENCIL | gvk::BIND_UNORDERED_ACCESS;
    u64 sums[3]{}, counts[3]{}, total = 0;
    std::unordered_map<std::string, u64> folders, buffers;
    for (const Row& row : rows)
    {
        total += row.size;
        const u32 kind = row.buffer ? 2 : (row.bind & kTargetBinds) ? 1 : 0;
        sums[kind] += row.size;
        ++counts[kind];
        if (kind == 0)
        {
            const size_t cut = row.name.find_first_of("\\/");
            folders[row.name.empty() ? "(unnamed)" : row.name.substr(0, cut)] += row.size;
        }
        else if (kind == 2)
        {
            std::string key = row.name;
            if (key.empty())
            {
                key = (row.bind & gvk::BIND_VERTEX_BUFFER) ? "(vertices)" : (row.bind & gvk::BIND_INDEX_BUFFER) ? "(indices)" :
                    (row.bind & gvk::BIND_UNORDERED_ACCESS) ? "(unordered access)" : (row.bind & gvk::BIND_SHADER_RESOURCE) ?
                    "(shader resource)" : "(other)";
            }
            buffers[key] += row.size;
        }
    }
    UINT64 budget = 0, usage = 0;
    QueryVideoMemory(device, budget, usage);
    u64 blocks = 0, used = 0, own = 0;
    d->memory.Census(blocks, used, own);
    Log("* [vram] budget %.0f MB, the process %.0f MB; resources %.0f MB in %u, allocator blocks %.0f MB (%.0f MB used), "
        "allocations of their own %.0f MB, upload pages %.0f MB",
        budget / kMB, usage / kMB, total / kMB, u32(rows.size()), blocks / kMB, used / kMB, own / kMB,
        d->uploadPages.BytesInUse() / kMB);
    Log("* [vram] system memory the card reads: %.0f MB, creation-time pages %.0f MB of it", d->memory.SystemBytes() / kMB,
        (d->init.PageBytes() + d->initGraphics.PageBytes()) / kMB);
    {
        u32 n[8]{};
        u64 size[8]{}, placed[8]{};
        d->memory.CensusKinds(n, size, placed);
        static constexpr const char* kKinds[8] = {"images", "buffers", "small images", "small buffers", "streamed images", "-",
            "small streamed images", "-"};
        std::string line;
        for (u32 k = 0; k < 8; ++k)
        {
            if (!n[k])
                continue;
            char part[256];
            snprintf(part, sizeof(part), "%s%s %u (%.0f of %.0f MB)", line.empty() ? "" : ", ", kKinds[k], n[k], placed[k] / kMB,
                size[k] / kMB);
            line += part;
        }
        Log("* [vram] blocks by kind: %s", line.c_str());
    }
    Log("* [vram] textures %.0f MB (%u), targets and storage images %.0f MB (%u), buffers %.0f MB (%u)", sums[0] / kMB,
        u32(counts[0]), sums[1] / kMB, u32(counts[1]), sums[2] / kMB, u32(counts[2]));
    const auto top = [&](const char* title, const std::unordered_map<std::string, u64>& groups, size_t n) {
        std::vector<std::pair<std::string, u64>> sorted(groups.begin(), groups.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::string line;
        for (size_t i = 0; i < sorted.size() && i < n; ++i)
        {
            char item[96];
            sprintf_s(item, "%s%s %.1f", i ? ", " : "", sorted[i].first.c_str(), sorted[i].second / kMB);
            line += item;
        }
        Log("* [vram] %s (MB): %s", title, line.c_str());
    };
    top("textures by folder", folders, 24);
    top("buffers by name", buffers, 24);
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.size > b.size; });
    u32 listed = 0;
    for (const Row& row : rows)
    {
        if (row.buffer || !(row.bind & kTargetBinds) || listed++ >= 60)
            continue;
        Log("* [vram] target %s: %ux%ux%u, format %u, %u mips, %u layers, %u samples, %.1f MB",
            row.name.empty() ? "(unnamed)" : row.name.c_str(), row.width, row.height, row.depth, row.format, row.mips,
            row.layers, row.samples, row.size / kMB);
    }
    listed = 0;
    for (const Row& row : rows)
    {
        if (row.buffer || (row.bind & kTargetBinds) || listed++ >= 30)
            continue;
        Log("* [vram] texture %s: %ux%ux%u, format %u, %u mips, %u layers, %.1f MB",
            row.name.empty() ? "(unnamed)" : row.name.c_str(), row.width, row.height, row.depth, row.format, row.mips,
            row.layers, row.size / kMB);
    }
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
