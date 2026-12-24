// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Context, part 2: state tracking, command buffers and submission, dynamic rendering with clears folded
// into load operations, batched barriers, Map/Unmap, copies, clears, resolves, mip generation, queries,
// deferred command lists, debug labels.
//
// A deferred context records its own primary command buffer without knowing what state the resources will
// be in when the list runs: it tracks the first access of every subresource as the list's requirement and
// the state it leaves behind. ExecuteCommandList meets the requirements with one barrier batch at the end
// of the immediate buffer and queues the list's buffer right after it - DOOM Eternal's "pre-barrier"
// scheme, with no secondary command buffers.
#include "vk_layer.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <new>
#include <numeric>

namespace gvk::impl
{
namespace
{

template <class... Args>
void Once(const char* fmt, Args... args)
{
    LogOnce(fmt, fmt, args...);
}

inline View* AsView(gvk::ShaderResourceView* v) { return static_cast<ShaderResourceView*>(v); }
inline View* AsView(gvk::RenderTargetView* v) { return static_cast<RenderTargetView*>(v); }
inline View* AsView(gvk::DepthStencilView* v) { return static_cast<DepthStencilView*>(v); }
inline View* AsView(gvk::UnorderedAccessView* v) { return static_cast<UnorderedAccessView*>(v); }

gvk::Object* ComOf(Resource* r)
{
    switch (r->dimension)
    {
    case gvk::RESOURCE_DIMENSION_BUFFER: return static_cast<gvk::Buffer*>(static_cast<Buffer*>(r));
    case gvk::RESOURCE_DIMENSION_TEXTURE1D: return static_cast<gvk::Texture1D*>(static_cast<Texture1D*>(r));
    case gvk::RESOURCE_DIMENSION_TEXTURE2D: return static_cast<gvk::Texture2D*>(static_cast<Texture2D*>(r));
    default: return static_cast<gvk::Texture3D*>(static_cast<Texture3D*>(r));
    }
}

void AddRefResource(Resource* r) { ComOf(r)->AddRef(); }
void ReleaseResource(Resource* r) { ComOf(r)->Release(); }

Query* AsQuery(gvk::Asynchronous* async)
{
    return static_cast<Query*>(static_cast<gvk::Query*>(async));
}

bool IsIntegerFormat(VkFormat f)
{
    switch (f)
    {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8_SINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_A2B10G10R10_UINT_PACK32:
    case VK_FORMAT_R16_UINT: case VK_FORMAT_R16_SINT: case VK_FORMAT_R16G16_UINT: case VK_FORMAT_R16G16_SINT:
    case VK_FORMAT_R16G16B16A16_UINT: case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32_UINT: case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R32G32_UINT: case VK_FORMAT_R32G32_SINT: case VK_FORMAT_R32G32B32_UINT: case VK_FORMAT_R32G32B32_SINT:
    case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_R32G32B32A32_SINT:
        return true;
    default:
        return false;
    }
}

bool IsSignedInteger(VkFormat f)
{
    switch (f)
    {
    case VK_FORMAT_R8_SINT: case VK_FORMAT_R8G8_SINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32B32_SINT: case VK_FORMAT_R32G32B32A32_SINT:
        return true;
    default:
        return false;
    }
}

} // namespace

VkClearColorValue ColorValue(VkFormat format, const FLOAT color[4])
{
    VkClearColorValue v{};
    if (IsIntegerFormat(format))
    {
        // Direct3D 11 converts the floats of a colour clear to the integer format.
        for (u32 i = 0; i < 4; ++i)
        {
            if (IsSignedInteger(format))
                v.int32[i] = i32(color[i]);
            else
                v.uint32[i] = color[i] <= 0.f ? 0u : u32(color[i]);
        }
    }
    else
        std::memcpy(v.float32, color, sizeof(float) * 4);
    return v;
}

namespace
{
VkImageSubresourceRange RangeOf(const Resource* r, const SubRange& range, VkImageAspectFlags aspect)
{
    // A 3D image has one layer: a view's W slices are depth, not layers.
    if (r->imageInfo.imageType == VK_IMAGE_TYPE_3D)
        return {aspect ? aspect : r->aspect, range.firstMip, range.mipCount, 0, VK_REMAINING_ARRAY_LAYERS};
    return {aspect ? aspect : r->aspect, range.firstMip, range.mipCount, range.firstLayer, range.layerCount};
}

SubRange WholeRange(const Resource* r)
{
    SubRange s;
    s.firstMip = 0;
    s.mipCount = r->mipLevels;
    s.firstLayer = 0;
    s.layerCount = r->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D ? 1 : r->arraySize;
    return s;
}

SubRange RangeOfSub(const Resource* r, u32 sub)
{
    SubRange s;
    s.firstMip = sub % r->mipLevels;
    s.mipCount = 1;
    s.firstLayer = sub / r->mipLevels;
    s.layerCount = 1;
    return s;
}

u32 LayerCountOf(const Resource* r)
{
    return r->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D ? 1 : r->arraySize;
}

u32 SubCountOf(const Resource* r)
{
    return r->IsBuffer() ? 1 : r->mipLevels * LayerCountOf(r);
}

VkImageMemoryBarrier2 MakeBarrier(Resource* r, u32 firstMip, u32 mips, u32 firstLayer, u32 layers, VkImageLayout from,
    VkImageLayout to, VkPipelineStageFlags2 srcStages, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStages,
    VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = srcStages ? srcStages : VK_PIPELINE_STAGE_2_NONE;
    b.srcAccessMask = srcAccess;
    b.dstStageMask = dstStages;
    b.dstAccessMask = dstAccess;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = r->image;
    b.subresourceRange = {r->aspect, firstMip, mips, firstLayer, layers};
    // All depth slices of a 3D image (the maintenance9 meaning of a layer count of 1 would be one slice).
    if (r->imageInfo.imageType == VK_IMAGE_TYPE_3D)
    {
        b.subresourceRange.baseArrayLayer = 0;
        b.subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;
    }
    return b;
}

bool SameState(const ImageState& a, const ImageState& b)
{
    return a.layout == b.layout && a.writeStages == b.writeStages && a.writeAccess == b.writeAccess &&
        a.readStages == b.readStages && a.readAccess == b.readAccess;
}

const char kLostFormat[] = "! the device is lost: %s skipped";
} // namespace

// ================================================================================================
// Annotations (gvk::UserDefinedAnnotation: the engine's PIX scopes become debug labels and marks of Device::trail)
// ================================================================================================

class Context::Labels final : public gvk::UserDefinedAnnotation
{
public:
    explicit Labels(Context* owner) : m_owner(owner) {}
    void BeginEvent(const char* name) override
    {
        const u32 depth = m_owner->openScopeCount++;
        if (depth >= kOpenScopes)
            return;
        // What a list of its own is recorded for runs inside a scope of the frame's: a lamp's shadow map has no marks.
        OpenScope& scope = m_owner->openScopes[depth];
        scope = {name, m_owner->IsDeferred() ? 0 : m_owner->device()->trail.Take(name, depth), false};
        if (m_owner->HasOpenCmd())
            Begin(m_owner->Cmd(), scope);
    }
    void EndEvent() override
    {
        if (!m_owner->openScopeCount)
            return;
        const u32 depth = --m_owner->openScopeCount;
        if (depth >= kOpenScopes)
            return;
        const OpenScope scope = m_owner->openScopes[depth];
        if (m_owner->HasOpenCmd() && Enabled())
            g_vk.vkCmdEndDebugUtilsLabelEXT(m_owner->Cmd());
        if (scope.begun)
            MarkEnd(scope.number);
    }

    // Labels stay balanced inside each command buffer; a scope's marks are written once, wherever it begins and ends.
    void Suspend(VkCommandBuffer cmd)
    {
        if (!Enabled())
            return;
        for (u32 i = 0; i < Open(); ++i)
            g_vk.vkCmdEndDebugUtilsLabelEXT(cmd);
    }
    void Resume(VkCommandBuffer cmd)
    {
        for (u32 i = 0; i < m_endedCount; ++i)
            Mark(cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, xraccount::ScopeTrail::EndPlace(m_ended[i]), m_ended[i]);
        m_endedCount = 0;
        for (u32 i = 0; i < Open(); ++i)
            Begin(cmd, m_owner->openScopes[i]);
    }

private:
    bool Enabled() const { return m_owner->device()->labels && g_vk.vkCmdBeginDebugUtilsLabelEXT; }
    u32 Open() const { return (std::min)(m_owner->openScopeCount, kOpenScopes); }
    void Begin(VkCommandBuffer cmd, OpenScope& scope)
    {
        if (Enabled())
        {
            VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
            label.pLabelName = scope.name;
            g_vk.vkCmdBeginDebugUtilsLabelEXT(cmd, &label);
        }
        if (scope.number && !scope.begun)
        {
            Mark(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, xraccount::ScopeTrail::BeginPlace(scope.number), scope.number);
            scope.begun = true;
        }
    }
    // A scope that ends between two command buffers is marked in the next one. No scope begins between them, so there are
    // never more of these than scopes that can be open.
    void MarkEnd(u32 number)
    {
        if (m_owner->HasOpenCmd())
            Mark(m_owner->Cmd(), VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, xraccount::ScopeTrail::EndPlace(number), number);
        else
            m_ended[m_endedCount++] = number;
    }
    void Mark(VkCommandBuffer cmd, VkPipelineStageFlags2 stage, size_t place, u32 number)
    {
        g_vk.vkCmdWriteBufferMarker2AMD(cmd, stage, m_owner->device()->trailMarks->buffer, place, number);
    }

    Context* m_owner;
    std::array<u32, kOpenScopes> m_ended{};
    u32 m_endedCount = 0;
};

void Context::PushLabel(const char* name)
{
    if (annotation)
        annotation->BeginEvent(name);
}

void Context::PopLabel()
{
    if (annotation)
        annotation->EndEvent();
}

gvk::UserDefinedAnnotation* Context::Annotation()
{
    return annotation;
}

// ================================================================================================
// State tracking
// ================================================================================================

namespace
{
// A resource's address as a table index: allocations are aligned, the low bits say nothing.
inline u32 ResourceHash(const Resource* resource)
{
    return u32((u64(reinterpret_cast<uintptr_t>(resource)) >> 4) * 0x9E3779B97F4A7C15ull >> 32);
}
} // namespace

StateTracker::Local& StateTracker::LocalOf(Resource* resource, u32 count)
{
    if (m_slots.empty())
        m_slots.assign(256, 0);
    u32 mask = u32(m_slots.size()) - 1;
    u32 at = ResourceHash(resource) & mask;
    for (; m_slots[at]; at = (at + 1) & mask)
    {
        Local& l = m_locals[m_slots[at] - 1];
        if (l.resource != resource)
            continue;
        if (l.count != count)
        {
            // (A resource has one number of subresources: a record of another is not this resource's.)
            l = Local{};
            l.resource = resource;
            l.count = count;
        }
        return l;
    }
    if ((m_locals.size() + 1) * 2 > m_slots.size())
    {
        m_slots.assign(m_slots.size() * 2, 0);
        mask = u32(m_slots.size()) - 1;
        for (u32 i = 0; i < m_locals.size(); ++i)
        {
            u32 to = ResourceHash(m_locals[i].resource) & mask;
            while (m_slots[to])
                to = (to + 1) & mask;
            m_slots[to] = i + 1;
        }
        at = ResourceHash(resource) & mask;
        while (m_slots[at])
            at = (at + 1) & mask;
    }
    m_slots[at] = u32(m_locals.size()) + 1;
    Local& l = m_locals.emplace_back();
    l.resource = resource;
    l.count = count;
    return l;
}

void StateTracker::Split(Local& l)
{
    l.base = u32(m_touched.size());
    const size_t end = size_t(l.base) + l.count;
    const ImageState read{l.layout, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, l.stages, l.access};
    m_first.resize(end, read);
    m_current.resize(end, read);
    m_touched.resize(end, l.onlyRead ? 1 : 0);
}

bool StateTracker::ReadWhole(Local& l, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
    if (IsWriteAccess(access) || (l.onlyRead && layout != l.layout && layout != VK_IMAGE_LAYOUT_UNDEFINED))
        return false;
    if (!l.onlyRead)
        l.layout = layout;
    l.onlyRead = true;
    l.stages |= stages;
    l.access |= access;
    return true;
}

bool StateTracker::Covered(const Local& l, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
    return l.onlyRead && (layout == l.layout || layout == VK_IMAGE_LAYOUT_UNDEFINED) && !(stages & ~l.stages) &&
        !(access & ~l.access);
}

void StateTracker::Summarize(Local& l)
{
    l.onlyRead = false;
    if (!l.count || m_touched[l.base] != 1)
        return;
    const ImageState& head = m_first[l.base];
    VkPipelineStageFlags2 stages = head.readStages;
    VkAccessFlags2 access = head.readAccess;
    for (u32 i = 1; i < l.count; ++i)
    {
        const ImageState& s = m_first[l.base + i];
        if (m_touched[l.base + i] != 1 || s.layout != head.layout)
            return;
        stages &= s.readStages;
        access &= s.readAccess;
    }
    l.onlyRead = true;
    l.layout = head.layout;
    l.stages = stages;
    l.access = access;
}

bool StateTracker::Access(Local& l, u32 sub, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access,
    VkPipelineStageFlags2& src, VkAccessFlags2& srcAccess, VkImageLayout& oldLayout)
{
    const bool write = IsWriteAccess(access);
    u8& touched = m_touched[l.base + sub];
    ImageState& first = m_first[l.base + sub];
    ImageState& cur = m_current[l.base + sub];
    if (!touched)
    {
        // The entry requirement: the immediate context puts the subresource there before the list runs.
        first = ImageState{layout, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, stages, access};
        cur = write ? ImageState{layout, stages, access, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE}
                    : ImageState{layout, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, stages, access};
        touched = write ? 2 : 1;
        return false;
    }
    if (touched == 1 && !write && (layout == first.layout || layout == VK_IMAGE_LAYOUT_UNDEFINED))
    {
        // More reads of what the list found: the requirement covers them too.
        first.readStages |= stages;
        first.readAccess |= access;
        cur.readStages |= stages;
        cur.readAccess |= access;
        return false;
    }
    touched = 2;
    return Transition(cur, layout, stages, access, src, srcAccess, oldLayout);
}

void StateTracker::Require(Resource* r, const SubRange& range, VkImageLayout layout, VkPipelineStageFlags2 stages,
    VkAccessFlags2 access, std::vector<VkImageMemoryBarrier2>& barriers)
{
    const u32 layers = LayerCountOf(r);
    const u32 count = r->mipLevels * layers;
    const bool whole = range.firstMip == 0 && range.mipCount >= r->mipLevels && range.firstLayer == 0 &&
        range.layerCount >= layers;
    VkPipelineStageFlags2 src = 0;
    VkAccessFlags2 srcAccess = 0;
    VkImageLayout old = VK_IMAGE_LAYOUT_UNDEFINED;
    Local* local = nullptr;
    if (!m_deferred)
    {
        if (r->heap)
        {
            if (!(r->passes & m_context->framePass) && !r->told)
                m_context->TellUnplanned(r);
            if (!r->held)
                m_context->TakeMemory(r, access);
        }
        if (r->states.empty())
            r->states.assign(1, ImageState{});
        if (r->uniform && whole)
        {
            if (Transition(r->states[0], layout, stages, access, src, srcAccess, old))
                barriers.push_back(MakeBarrier(r, 0, r->mipLevels, 0, layers, old, layout, src, srcAccess, stages, access));
            return;
        }
        if (r->uniform)
        {
            const ImageState s = r->states[0];
            r->states.assign(count, s);
            r->uniform = false;
        }
    }
    else
    {
        local = &LocalOf(r, count);
        if (Covered(*local, layout, stages, access))
            return;
        if (local->base == Local::kWhole)
        {
            if (whole && ReadWhole(*local, layout, stages, access))
                return;
            Split(*local);
        }
    }
    for (u32 layer = range.firstLayer; layer < range.firstLayer + range.layerCount && layer < layers; ++layer)
    {
        for (u32 mip = range.firstMip; mip < range.firstMip + range.mipCount && mip < r->mipLevels; ++mip)
        {
            const u32 sub = mip + layer * r->mipLevels;
            const bool barrier = local ? Access(*local, sub, layout, stages, access, src, srcAccess, old) :
                                         Transition(r->states[sub], layout, stages, access, src, srcAccess, old);
            if (!barrier)
                continue;
            // Merge with the previous barrier when it is the neighbouring mip of the same transition.
            if (!barriers.empty())
            {
                VkImageMemoryBarrier2& last = barriers.back();
                VkImageSubresourceRange& lr = last.subresourceRange;
                if (last.image == r->image && last.oldLayout == old && last.newLayout == layout &&
                    last.srcStageMask == (src ? src : VK_PIPELINE_STAGE_2_NONE) && last.srcAccessMask == srcAccess &&
                    last.dstStageMask == stages && last.dstAccessMask == access && lr.baseArrayLayer == layer &&
                    lr.layerCount == 1 && lr.baseMipLevel + lr.levelCount == mip)
                {
                    ++lr.levelCount;
                    continue;
                }
            }
            barriers.push_back(MakeBarrier(r, mip, 1, layer, 1, old, layout, src, srcAccess, stages, access));
        }
    }
    if (local)
    {
        // A read of the whole resource may leave it only read; anything else of a record that was so ends that.
        if (whole && !IsWriteAccess(access))
            Summarize(*local);
        else if (local->onlyRead)
            Summarize(*local);
        return;
    }
    // Back to one state when the whole resource agrees again.
    if (!r->uniform && whole)
    {
        bool same = true;
        for (u32 i = 1; i < count && same; ++i)
            same = SameState(r->states[i], r->states[0]);
        if (same)
        {
            r->states.resize(1);
            r->uniform = true;
        }
    }
}

bool StateTracker::RequireBuffer(Resource* r, VkPipelineStageFlags2 stages, VkAccessFlags2 access,
    VkPipelineStageFlags2& src, VkAccessFlags2& srcAccess)
{
    VkImageLayout old;
    if (!m_deferred)
        return Transition(r->bufferState, VK_IMAGE_LAYOUT_UNDEFINED, stages, access, src, srcAccess, old);
    Local& l = LocalOf(r, 1);
    if (Covered(l, VK_IMAGE_LAYOUT_UNDEFINED, stages, access))
        return false;
    if (l.base == Local::kWhole)
    {
        if (ReadWhole(l, VK_IMAGE_LAYOUT_UNDEFINED, stages, access))
            return false;
        Split(l);
    }
    const bool barrier = Access(l, 0, VK_IMAGE_LAYOUT_UNDEFINED, stages, access, src, srcAccess, old);
    Summarize(l);
    return barrier;
}

void StateTracker::Harvest(std::vector<CommandList::Requirement>& out)
{
    for (const Local& l : m_locals)
    {
        if (l.base == Local::kWhole)
        {
            if (!l.onlyRead)
                continue;
            CommandList::Requirement& req = out.emplace_back();
            req.resource = l.resource;
            req.subresource = ~0u;
            req.layout = l.layout;
            req.stages = l.stages;
            req.access = l.access;
            req.last = ImageState{l.layout, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, l.stages, l.access};
            req.written = false;
            continue;
        }
        const u8* touched = m_touched.data() + l.base;
        const ImageState* first = m_first.data() + l.base;
        const ImageState* current = m_current.data() + l.base;
        // One requirement for the whole resource when every subresource agrees.
        bool uniform = l.count > 0;
        for (u32 i = 0; i < l.count && uniform; ++i)
            uniform = touched[i] == touched[0] && SameState(first[i], first[0]) && SameState(current[i], current[0]);
        for (u32 i = 0; i < l.count; ++i)
        {
            if (!touched[i])
                continue;
            CommandList::Requirement req{};
            req.resource = l.resource;
            req.subresource = uniform ? ~0u : i;
            req.layout = first[i].layout;
            req.stages = first[i].readStages;
            req.access = first[i].readAccess;
            req.last = current[i];
            req.written = touched[i] == 2;
            out.push_back(req);
            if (uniform)
                break;
        }
    }
    Reset();
}

void StateTracker::Reset()
{
    if (!m_locals.empty())
        std::fill(m_slots.begin(), m_slots.end(), 0u);
    m_locals.clear();
    m_first.clear();
    m_current.clear();
    m_touched.clear();
}

// ================================================================================================
// Lifecycle
// ================================================================================================

Context::Context(Device* device, bool deferred, u32 index) : DeviceChild(device), m_deferred(deferred), m_index(index)
{
    descriptors.Init(device);
    upload.Init(&device->frameMemory);
    tracker.Init(this, deferred);
    dynamicHeap = new (std::nothrow) DynamicHeap(device);
    listSerial = device->listSerials.fetch_add(1, std::memory_order_relaxed);
    annotation = new (std::nothrow) Labels(this);
    VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT | VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    info.queueFamilyIndex = device->graphicsFamily;
    if (g_vk.vkCreateCommandPool(device->vk, &info, nullptr, &m_pool) != VK_SUCCESS)
        m_pool = VK_NULL_HANDLE;
    try
    {
        imageBarriers.reserve(64);
        writtenSets.Reserve(1024);
    }
    catch (...)
    {
    }
}

Context::~Context()
{
    // A queued job may still use a command buffer of this context's pool.
    m_device->submitter.Drain();
    // Sections left open put their bindings back, and the references go with the rest.
    while (!sections.empty())
        RestoreSection();
    ReleaseBindings();
    DropKeptClears();
    if (!renamed.empty() || !listRetired.empty())
    {
        // An open list nobody will finish.
        std::vector<CommandList::Rename> renames;
        std::vector<std::pair<DynamicHeap*, UploadAlloc>> retired;
        try
        {
            HarvestVersions(renames, retired);
        }
        catch (const std::bad_alloc&)
        {
        }
        DropListVersions(renames, retired);
    }
    if (holdsFrame)
        m_device->LetFrameGo();
    for (Query* q : endedQueries)
        q->Release();
    endedQueries.clear();
    for (Query* q : activeQueries)
        q->Release();
    activeQueries.clear();
    for (Resource* r : pendingReadback)
        ReleaseResource(r);
    pendingReadback.clear();
    Device* dev = m_device;
    // Queued buffers of other contexts go back to them; ours die with the pool.
    {
        std::lock_guard lock(m_queuedLock);
        for (const Queued& q : m_queued)
        {
            if (q.owner && q.owner != this)
            {
                std::vector<VkCommandBuffer> one{q.buffer};
                q.owner->ReturnBuffers(one, 0);
                q.owner->Release();
            }
        }
        m_queued.clear();
    }
    if (m_cmd)
    {
        g_vk.vkEndCommandBuffer(m_cmd);
        m_cmd = VK_NULL_HANDLE;
    }
    // Buffers may still run on the GPU: the pool goes after it.
    if (m_pool)
    {
        const VkCommandPool pool = m_pool;
        dev->releaser.Defer([dev, pool] { g_vk.vkDestroyCommandPool(dev->vk, pool, nullptr); });
        m_pool = VK_NULL_HANDLE;
    }
    descriptors.Shutdown();
    if (dynamicHeap && dynamicHeap->Orphan())
        delete dynamicHeap;
    dynamicHeap = nullptr;
    delete annotation;
    annotation = nullptr;
}

// ================================================================================================
// Command buffers and submission
// ================================================================================================

VkCommandBuffer Context::BeginBuffer()
{
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    {
        std::lock_guard lock(m_poolLock);
        const u64 done = m_device->timeline.Completed(m_device->vk);
        for (size_t i = 0; i < m_free.size(); ++i)
        {
            if (m_free[i].second <= done)
            {
                cmd = m_free[i].first;
                m_free[i] = m_free.back();
                m_free.pop_back();
                break;
            }
        }
    }
    if (!cmd)
    {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = m_pool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 1;
        if (g_vk.vkAllocateCommandBuffers(m_device->vk, &alloc, &cmd) != VK_SUCCESS)
            return VK_NULL_HANDLE;
    }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (g_vk.vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return cmd;
}

void Context::OpenCmd()
{
    if (!m_pool || m_device->lost)
        return;
    const VkCommandBuffer cmd = BeginBuffer();
    if (!cmd)
        return;
    m_cmd = cmd;
    InvalidateApplied();
    if (annotation)
        annotation->Resume(cmd);
}

VkCommandBuffer Context::Cmd()
{
    if (!m_cmd)
        OpenCmd();
    return m_cmd;
}

VkCommandBuffer Context::CloseOwn()
{
    if (!m_cmd)
        return VK_NULL_HANDLE;
    EndRendering();
    FlushBarriers();
    if (annotation)
        annotation->Suspend(m_cmd);
    const VkCommandBuffer cmd = m_cmd;
    m_cmd = VK_NULL_HANDLE;
    const VkResult result = g_vk.vkEndCommandBuffer(cmd);
    if (result != VK_SUCCESS)
    {
        m_device->ReportLost(result);
        std::vector<VkCommandBuffer> one{cmd};
        ReturnBuffers(one, 0);
        return VK_NULL_HANDLE;
    }
    return cmd;
}

void Context::ReturnBuffers(std::vector<VkCommandBuffer>& buffers, u64 value)
{
    std::lock_guard lock(m_poolLock);
    for (VkCommandBuffer b : buffers)
    {
        if (b)
            m_free.emplace_back(b, value);
    }
    buffers.clear();
}

void Context::ProbeSubmit(std::vector<VkCommandBufferSubmitInfo>& buffers, u64 value, bool present,
    std::vector<VkCommandBuffer>& probeBuffers)
{
    Device::SubmitProbes& p = m_device->probes;
    ReadProbes();
    if (p.pending.size() >= Device::SubmitProbes::kPairs)
        return;
    const VkCommandBuffer first = BeginBuffer();
    const VkCommandBuffer last = first ? BeginBuffer() : VK_NULL_HANDLE;
    if (!last)
    {
        if (first)
        {
            g_vk.vkEndCommandBuffer(first);
            probeBuffers.push_back(first);
        }
        return;
    }
    const u32 pair = p.next;
    p.next = (p.next + 1) % Device::SubmitProbes::kPairs;
    g_vk.vkCmdResetQueryPool(first, p.pool, pair * 2, 2);
    g_vk.vkCmdWriteTimestamp2(first, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, p.pool, pair * 2);
    g_vk.vkCmdWriteTimestamp2(last, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, p.pool, pair * 2 + 1);
    g_vk.vkEndCommandBuffer(first);
    g_vk.vkEndCommandBuffer(last);
    VkCommandBufferSubmitInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    info.commandBuffer = first;
    buffers.insert(buffers.begin(), info);
    info.commandBuffer = last;
    buffers.push_back(info);
    probeBuffers.push_back(first);
    probeBuffers.push_back(last);
    const u32 place = present ? Device::SubmitProbes::kPlaces - 1 : std::min(p.place, Device::SubmitProbes::kPlaces - 2);
    p.place = present ? 0 : p.place + 1;
    p.pending.push_back({value, pair, place});
}

void Context::ReadProbes()
{
    Device* dev = m_device;
    Device::SubmitProbes& p = dev->probes;
    if (p.pending.empty())
        return;
    const u64 done = dev->timeline.Completed(dev->vk);
    const double period = dev->limits.timestampPeriod > 0.f ? double(dev->limits.timestampPeriod) : 1.0;
    size_t read = 0;
    for (; read < p.pending.size() && p.pending[read].value <= done; ++read)
    {
        const Device::SubmitProbes::Pending& e = p.pending[read];
        u64 t[2]{};
        if (g_vk.vkGetQueryPoolResults(dev->vk, p.pool, e.pair * 2, 2, sizeof(t), t, sizeof(u64), VK_QUERY_RESULT_64_BIT) !=
            VK_SUCCESS)
            continue;
        const u64 start = std::max(t[0], p.lastEnd);
        if (p.lastEnd && t[0] > p.lastEnd)
        {
            const u64 gap = u64(double(t[0] - p.lastEnd) * period);
            p.idleNs[e.place] += gap;
            if (gap > 100000)
                ++p.gapsOver100us[e.place];
            p.maxGapNs = std::max(p.maxGapNs, gap);
        }
        if (t[1] > start)
            p.busyNs += u64(double(t[1] - start) * period);
        p.lastEnd = std::max(p.lastEnd, t[1]);
    }
    p.pending.erase(p.pending.begin(), p.pending.begin() + read);
}

void Context::InvalidateApplied()
{
    applied = Applied{};
    for (StageBindings& sb : stages)
    {
        sb.dirty = true;
        sb.offsetsDirty = true;
    }
    m_rendering = false;
    m_targetsDirty = true;
}

bool Context::Unsubmitted()
{
    if (m_cmd || !endedQueries.empty() || !pendingReadback.empty())
        return true;
    std::lock_guard lock(m_queuedLock);
    return !m_queued.empty();
}

u64 Context::Submit(VkSemaphore waitAcquire, VkSemaphore signalPresent)
{
    Device* dev = m_device;
    Timeline& timeline = dev->timeline;
    if (m_deferred)
    {
        Once("Submit on a deferred context ignored");
        return timeline.NextValue() - 1;
    }
    if (m_cmd)
        FlushPassLoads();
    const u64 initValue = dev->init.Flush();
    const u64 initGraphicsValue = dev->transferQueue ? dev->initGraphics.Flush() : 0;
    std::unique_lock queuedLock(m_queuedLock);
    if (!m_cmd && m_queued.empty() && endedQueries.empty() && pendingReadback.empty() && !initValue &&
        !initGraphicsValue && !waitAcquire && !signalPresent)
    {
        if (dev->stream)
            dev->stream->NoteSubmit();
        return timeline.NextValue() - 1;
    }

    const VkCommandBuffer own = CloseOwn();
    SubmitJob& job = dev->submitJob;
    job.Clear();
    std::vector<VkCommandBufferSubmitInfo>& buffers = job.buffers;
    buffers.reserve(m_queued.size() + 1);
    for (const Queued& q : m_queued)
    {
        VkCommandBufferSubmitInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        info.commandBuffer = q.buffer;
        buffers.push_back(info);
    }
    if (own)
    {
        VkCommandBufferSubmitInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        info.commandBuffer = own;
        buffers.push_back(info);
    }

    VkSemaphoreSubmitInfo* const waits = job.waits;
    u32& waitCount = job.waitCount;
    // Creation-time copies first: everything after them may read what they wrote.
    const u64 initDone = dev->init.LastSubmitted();
    if (initDone > m_initWaited)
    {
        Stat(Device::StatInitWaits);
        waits[waitCount] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        waits[waitCount].semaphore = dev->init.timeline().Handle();
        waits[waitCount].value = initDone;
        waits[waitCount].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        ++waitCount;
        m_initWaited = initDone;
    }
    if (dev->transferQueue)
    {
        const u64 graphicsDone = dev->initGraphics.LastSubmitted();
        if (graphicsDone > m_initGraphicsWaited)
        {
            waits[waitCount] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            waits[waitCount].semaphore = dev->initGraphics.timeline().Handle();
            waits[waitCount].value = graphicsDone;
            waits[waitCount].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            ++waitCount;
            m_initGraphicsWaited = graphicsDone;
        }
    }
    if (waitAcquire)
    {
        waits[waitCount] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        waits[waitCount].semaphore = waitAcquire;
        waits[waitCount].stageMask = SwapChain::kAcquireStages;
        ++waitCount;
    }
    const u64 value = timeline.Take();
    VkSemaphoreSubmitInfo* const signals = job.signals;
    u32& signalCount = job.signalCount;
    signals[signalCount] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signals[signalCount].semaphore = timeline.Handle();
    signals[signalCount].value = value;
    signals[signalCount].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    ++signalCount;
    if (signalPresent)
    {
        signals[signalCount] = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        signals[signalCount].semaphore = signalPresent;
        signals[signalCount].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        ++signalCount;
    }
    job.submit = true;
    job.value = value;
    std::vector<VkCommandBuffer> probeBuffers;
    if (dev->probes.pool)
        ProbeSubmit(buffers, value, waitAcquire != VK_NULL_HANDLE, probeBuffers);
    if (dev->submitter.Running())
        dev->submitter.Push(job);
    else
        dev->RunSubmitJob(job);
    Stat(Device::StatSubmits);

    for (const Queued& q : m_queued)
    {
        std::vector<VkCommandBuffer> one{q.buffer};
        if (q.owner && q.owner != this)
        {
            q.owner->ReturnBuffers(one, value);
            q.owner->Release();
        }
        else
            ReturnBuffers(one, value);
    }
    m_queued.clear();
    queuedLock.unlock();
    if (own)
    {
        std::vector<VkCommandBuffer> one{own};
        ReturnBuffers(one, value);
    }
    if (!probeBuffers.empty())
        ReturnBuffers(probeBuffers, value);
    for (Query* q : endedQueries)
    {
        // A query begun again since its End finishes with a later submission.
        if (!q->active)
            q->value = value;
        q->Release();
    }
    endedQueries.clear();
    for (Resource* r : pendingReadback)
    {
        r->lastGpuWrite = value;
        r->gpuWritePending = false;
        ReleaseResource(r);
    }
    pendingReadback.clear();

    workSinceSubmit = 0;
    // Frames end at Present; work that never presents (long loads) would keep its frame memory forever. With the
    // recording thread the writer ends such frames itself: it tags its memory with the frames it counts.
    if (dev->stream)
        dev->stream->NoteSubmit();
    else if (!signalPresent && dev->frameMemory.BytesInUse() > kEmergencyFrameBytes)
    {
        std::lock_guard frameLock(dev->frameLock);
        if (!dev->frameHolds.load(std::memory_order_acquire))
        {
            Once("~ no Present for a long time: frame memory is recycled at a submission");
            dev->EndFrame(value, true);
        }
    }
    return value;
}

void Device::SetSubmitThread(bool enabled)
{
    if (enabled == submitter.Running())
        return;
    try
    {
        if (enabled)
            submitter.Start([this](SubmitJob& job) { RunSubmitJob(job); }, "xrVulkan submit");
        else
            submitter.Stop();
    }
    catch (const std::system_error&)
    {
        Once("the submit thread cannot start: submissions stay on the render thread");
    }
}

void Device::RunSubmitJob(SubmitJob& job)
{
    if (job.submit)
    {
        VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.waitSemaphoreInfoCount = job.waitCount;
        submit.pWaitSemaphoreInfos = job.waits;
        submit.commandBufferInfoCount = u32(job.buffers.size());
        submit.pCommandBufferInfos = job.buffers.data();
        submit.signalSemaphoreInfoCount = job.signalCount;
        submit.pSignalSemaphoreInfos = job.signals;
        VkResult result;
        {
            const Zone zone("submits");
            std::lock_guard lock(graphicsQueueLock);
            result = g_vk.vkQueueSubmit2(graphicsQueue, 1, &submit, VK_NULL_HANDLE);
        }
        if (result != VK_SUCCESS)
        {
            ReportLost(result);
            VkSemaphoreSignalInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO};
            info.semaphore = timeline.Handle();
            info.value = job.value;
            g_vk.vkSignalSemaphore(vk, &info);
        }
    }
    if (job.present)
        job.present->PresentFromThread(job);
}

// ================================================================================================
// Rendering
// ================================================================================================

bool Context::RenderingKey::operator==(const RenderingKey& o) const
{
    return colorCount == o.colorCount && depth == o.depth && rate == o.rate && width == o.width && height == o.height &&
        layers == o.layers && dsvFlags == o.dsvFlags && !std::memcmp(color, o.color, sizeof(VkImageView) * colorCount);
}

Context::RenderingKey Context::CurrentTargets()
{
    RenderingKey key;
    key.colorCount = numRTVs;
    u32 width = ~0u, height = ~0u, layers = ~0u;
    auto fit = [&](View* v) {
        Resource* r = v->resource;
        width = (std::min)(width, (std::max)(1u, r->width >> v->range.firstMip));
        height = (std::min)(height, (std::max)(1u, r->height >> v->range.firstMip));
        layers = (std::min)(layers, v->range.layerCount);
    };
    for (u32 i = 0; i < numRTVs; ++i)
    {
        if (!rtvs[i])
            continue;
        View* v = AsView(rtvs[i]);
        key.color[i] = v->imageView;
        fit(v);
    }
    if (dsv)
    {
        View* v = AsView(dsv);
        key.depth = v->imageView;
        key.dsvFlags = v->dsvFlags;
        fit(v);
    }
    if (width == ~0u)
    {
        // No attachments (UAV-only or empty rendering): the viewport's extent.
        const gvk::Viewport& vp = viewports[0];
        width = u32((std::max)(1.f, vp.TopLeftX + vp.Width));
        height = u32((std::max)(1.f, vp.TopLeftY + vp.Height));
        layers = 1;
    }
    key.width = width;
    key.height = height;
    key.layers = (std::max)(1u, layers);
    if (shadingRateImage && rateImage && m_device->caps.shadingRate)
    {
        // A rate image belongs to the targets it was made for. Over a target of another size its tiles name
        // unrelated pixels (a simulation's volume read the frame's top left corner), so there it is absent.
        Resource* r = Resource::From(rateImage);
        const u32 texel = m_device->caps.shadingRateTexel ? m_device->caps.shadingRateTexel : 16;
        if (r && r->IsImage() && (r->imageInfo.usage & VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR) &&
            r->imageInfo.extent.width == (width + texel - 1) / texel && r->imageInfo.extent.height == (height + texel - 1) / texel)
            key.rate = RateView(r);
    }
    return key;
}

VkImageView Context::RateView(Resource* r)
{
    if (r->rateView)
        return r->rateView;
    VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    info.image = r->image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = VK_FORMAT_R8_UINT;
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageViewUsageCreateInfo usage{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO};
    usage.usage = VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
    info.pNext = &usage;
    if (g_vk.vkCreateImageView(m_device->vk, &info, nullptr, &r->rateView) != VK_SUCCESS)
        r->rateView = VK_NULL_HANDLE;
    return r->rateView;
}

bool Context::BeginRendering()
{
    if (m_rendering)
        return true;
    if (!Cmd())
        return false;
    const RenderingKey key = CurrentTargets();
    VkRenderingAttachmentInfo colors[kMaxRTVs]{};
    for (u32 i = 0; i < numRTVs; ++i)
    {
        VkRenderingAttachmentInfo& a = colors[i];
        a = VkRenderingAttachmentInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (!rtvs[i])
            continue;
        View* v = AsView(rtvs[i]);
        Resource* r = v->resource;
        a.imageView = key.color[i];
        a.imageLayout = (r->bindFlags & gvk::BIND_UNORDERED_ACCESS) ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
        a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = (pass.colorDontStore >> i & 1) ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        if (pass.colorClear >> i & 1)
        {
            a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            a.clearValue = pass.color[i];
        }
        else if (pass.colorDiscard >> i & 1)
            a.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    pass.colorClear = pass.colorDiscard = 0;
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    VkRenderingAttachmentInfo stencil{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    bool hasDepth = false, hasStencil = false;
    if (dsv)
    {
        View* v = AsView(dsv);
        Resource* r = v->resource;
        hasDepth = (r->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
        hasStencil = (r->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
        VkImageLayout layout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
        const bool depthRO = (v->dsvFlags & gvk::DSV_READ_ONLY_DEPTH) != 0;
        const bool stencilRO = (v->dsvFlags & gvk::DSV_READ_ONLY_STENCIL) != 0 || !hasStencil;
        if (r->bindFlags & gvk::BIND_UNORDERED_ACCESS)
            layout = VK_IMAGE_LAYOUT_GENERAL;
        else if (depthRO && stencilRO)
            layout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        else if (depthRO)
            layout = VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL;
        else if (stencilRO && hasStencil)
            layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL;
        for (VkRenderingAttachmentInfo* a : {&depth, &stencil})
        {
            a->imageView = key.depth;
            a->imageLayout = layout;
            a->loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            a->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        }
        // A read-only plane is not written back (no needless decompression or store traffic).
        if (depthRO)
            depth.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
        if (stencilRO)
            stencil.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
        if (pass.depthDontStore & VK_IMAGE_ASPECT_DEPTH_BIT)
            depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        if (pass.depthDontStore & VK_IMAGE_ASPECT_STENCIL_BIT)
            stencil.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        if (pass.depthClear & VK_IMAGE_ASPECT_DEPTH_BIT)
        {
            depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth.clearValue = pass.depth;
            depth.storeOp = (pass.depthDontStore & VK_IMAGE_ASPECT_DEPTH_BIT) ? VK_ATTACHMENT_STORE_OP_DONT_CARE :
                                                                                  VK_ATTACHMENT_STORE_OP_STORE;
        }
        else if (pass.depthDiscard & VK_IMAGE_ASPECT_DEPTH_BIT)
            depth.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        if (pass.depthClear & VK_IMAGE_ASPECT_STENCIL_BIT)
        {
            stencil.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            stencil.clearValue = pass.depth;
            stencil.storeOp = (pass.depthDontStore & VK_IMAGE_ASPECT_STENCIL_BIT) ? VK_ATTACHMENT_STORE_OP_DONT_CARE :
                                                                                  VK_ATTACHMENT_STORE_OP_STORE;
        }
        else if (pass.depthDiscard & VK_IMAGE_ASPECT_STENCIL_BIT)
            stencil.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    pass.depthClear = pass.depthDiscard = 0;
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {key.width, key.height}};
    info.layerCount = key.layers;
    info.colorAttachmentCount = numRTVs;
    info.pColorAttachments = colors;
    info.pDepthAttachment = hasDepth ? &depth : nullptr;
    info.pStencilAttachment = hasStencil ? &stencil : nullptr;
    VkRenderingFragmentShadingRateAttachmentInfoKHR rate{VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR};
    if (key.rate)
    {
        rate.imageView = key.rate;
        rate.imageLayout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
        const u32 texel = m_device->caps.shadingRateTexel ? m_device->caps.shadingRateTexel : 16;
        rate.shadingRateAttachmentTexelSize = {texel, texel};
        info.pNext = &rate;
    }
    g_vk.vkCmdBeginRendering(m_cmd, &info);
    m_rendering = true;
    if (!(m_renderingKey.rate == key.rate))
    {
        applied.pipelineDirty = true;
        applied.rateDirty = true;
    }
    m_renderingKey = key;
    m_targetsDirty = false;
    Stat(Device::StatRenderings);
    ResumeQueries();
    return true;
}

void Context::EndRendering()
{
    if (!m_rendering)
        return;
    SuspendQueries();
    g_vk.vkCmdEndRendering(m_cmd);
    m_rendering = false;
}

void Context::SuspendQueries()
{
    Device* dev = m_device;
    if (openStatistics.pool)
    {
        g_vk.vkCmdEndQuery(m_cmd, openStatistics.pool, openStatistics.index);
        try
        {
            listStatistics.push_back(openStatistics);
        }
        catch (...)
        {
            Once("~ the statistics of a rendering are lost (out of memory)");
        }
        openStatistics = {};
    }
    for (Query* q : activeQueries)
    {
        if (!q->begun)
            continue;
        g_vk.vkCmdEndQuery(m_cmd, q->slot.pool, q->slot.index);
        q->begun = false;
        // The part ended here counts; the query continues in a new slot at the next rendering.
        try
        {
            q->parts.push_back(q->slot);
        }
        catch (...)
        {
            Once("~ a query split by a rendering boundary lost a part (out of memory)");
        }
        q->slot = dev->queryPools.Allocate(PoolType(q->m_desc.Query));
        q->slotUsed = false;
    }
}

void Context::ResumeQueries()
{
    if (m_deferred && !openStatistics.pool && m_device->CountsStatistics())
    {
        openStatistics = m_device->queryPools.Allocate(VK_QUERY_TYPE_PIPELINE_STATISTICS);
        if (openStatistics.pool)
            g_vk.vkCmdBeginQuery(m_cmd, openStatistics.pool, openStatistics.index, 0);
    }
    for (Query* q : activeQueries)
    {
        if (q->begun || !q->slot.pool)
            continue;
        g_vk.vkCmdBeginQuery(m_cmd, q->slot.pool, q->slot.index, 0);
        q->begun = true;
        q->slotUsed = true;
    }
}

void Context::KeepClear(gvk::Object* iface, View* view, VkImageAspectFlags aspects, const VkClearValue& value)
{
    for (u32 k = 0; k < keptCount; ++k)
    {
        KeptClear& kc = keptClears[k];
        if (kc.view != view)
            continue;
        // The later clear of a plane stands.
        if (aspects & VK_IMAGE_ASPECT_COLOR_BIT)
            kc.value = value;
        if (aspects & VK_IMAGE_ASPECT_DEPTH_BIT)
            kc.value.depthStencil.depth = value.depthStencil.depth;
        if (aspects & VK_IMAGE_ASPECT_STENCIL_BIT)
            kc.value.depthStencil.stencil = value.depthStencil.stencil;
        kc.aspects |= aspects;
        return;
    }
    if (keptCount == std::size(keptClears))
        FlushKeptClears();
    iface->AddRef();
    keptClears[keptCount++] = KeptClear{iface, view, aspects, value};
}

void Context::KeepPassLoads()
{
    // (Contents a pass discards are undefined until it writes them: nothing to keep.)
    for (u32 i = 0; i < numRTVs; ++i)
    {
        if ((pass.colorClear >> i & 1) && rtvs[i])
            KeepClear(rtvs[i], AsView(rtvs[i]), VK_IMAGE_ASPECT_COLOR_BIT, pass.color[i]);
    }
    if (pass.depthClear && dsv)
        KeepClear(dsv, AsView(dsv), pass.depthClear, pass.depth);
    pass.colorClear = pass.colorDiscard = 0;
    pass.depthClear = pass.depthDiscard = 0;
}

void Context::TakeKeptClears()
{
    for (u32 k = 0; k < keptCount;)
    {
        KeptClear& kc = keptClears[k];
        bool taken = false;
        if (kc.aspects & VK_IMAGE_ASPECT_COLOR_BIT)
        {
            for (u32 i = 0; i < numRTVs && !taken; ++i)
            {
                if (!rtvs[i] || AsView(rtvs[i]) != kc.view)
                    continue;
                pass.colorClear |= 1u << i;
                pass.colorDiscard &= ~(1u << i);
                pass.color[i] = kc.value;
                taken = true;
            }
        }
        else if (dsv && AsView(dsv) == kc.view)
        {
            pass.depthClear |= kc.aspects;
            pass.depthDiscard &= ~kc.aspects;
            if (kc.aspects & VK_IMAGE_ASPECT_DEPTH_BIT)
                pass.depth.depthStencil.depth = kc.value.depthStencil.depth;
            if (kc.aspects & VK_IMAGE_ASPECT_STENCIL_BIT)
                pass.depth.depthStencil.stencil = kc.value.depthStencil.stencil;
            taken = true;
        }
        if (!taken)
        {
            ++k;
            continue;
        }
        kc.iface->Release();
        kc = keptClears[--keptCount];
        keptClears[keptCount] = KeptClear{};
    }
    if (keptCount)
        FlushKeptClears();
}

void Context::DropKeptClears()
{
    for (u32 k = 0; k < keptCount; ++k)
    {
        keptClears[k].iface->Release();
        keptClears[k] = KeptClear{};
    }
    keptCount = 0;
}

void Context::FlushKeptClears()
{
    if (!keptCount)
        return;
    if (!Cmd())
    {
        DropKeptClears();
        return;
    }
    EndRendering();
    for (u32 k = 0; k < keptCount; ++k)
    {
        const KeptClear& kc = keptClears[k];
        Resource* r = kc.view->resource;
        RequireImage(r, kc.view->range, TransferLayout(r, true), VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    FlushBarriers();
    for (u32 k = 0; k < keptCount; ++k)
    {
        const KeptClear& kc = keptClears[k];
        Resource* r = kc.view->resource;
        const VkImageSubresourceRange range = RangeOf(r, kc.view->range, kc.aspects);
        const VkImageLayout layout = TransferLayout(r, true);
        if (kc.aspects & VK_IMAGE_ASPECT_COLOR_BIT)
            g_vk.vkCmdClearColorImage(m_cmd, r->image, layout, &kc.value.color, 1, &range);
        else
            g_vk.vkCmdClearDepthStencilImage(m_cmd, r->image, layout, &kc.value.depthStencil, 1, &range);
    }
    Stat(Device::StatOwnClears, keptCount);
    DropKeptClears();
    applied.hazardsDirty = true;
}

void Context::FlushPassLoads()
{
    if (keptCount)
        FlushKeptClears();
    if (!pass.LoadsPending())
        return;
    // Contents a pass discards are undefined until it writes them: nothing to record.
    pass.colorDiscard = 0;
    pass.depthDiscard = 0;
    if (!pass.colorClear && !pass.depthClear)
        return;
    if (!Cmd())
        return;
    // Inside the rendering of its attachments a pass clears them in place.
    if (m_rendering && !m_targetsDirty)
    {
        VkClearAttachment attachments[kMaxRTVs + 1];
        u32 count = 0;
        for (u32 i = 0; i < numRTVs; ++i)
        {
            if ((pass.colorClear >> i & 1) && rtvs[i])
                attachments[count++] = {VK_IMAGE_ASPECT_COLOR_BIT, i, pass.color[i]};
        }
        if (pass.depthClear && dsv)
            attachments[count++] = {pass.depthClear, 0, pass.depth};
        pass.colorClear = 0;
        pass.depthClear = 0;
        if (count)
        {
            const VkClearRect rect{{{0, 0}, {m_renderingKey.width, m_renderingKey.height}}, 0, m_renderingKey.layers};
            g_vk.vkCmdClearAttachments(m_cmd, count, attachments, 1, &rect);
            Stat(Device::StatOwnClears, count);
        }
        return;
    }
    EndRendering();
    struct Target
    {
        View* view;
        VkImageAspectFlags aspects;
        VkClearValue value;
    };
    Target targets[kMaxRTVs + 1];
    u32 count = 0;
    for (u32 i = 0; i < numRTVs; ++i)
    {
        if ((pass.colorClear >> i & 1) && rtvs[i])
            targets[count++] = {AsView(rtvs[i]), VK_IMAGE_ASPECT_COLOR_BIT, pass.color[i]};
    }
    if (pass.depthClear && dsv)
        targets[count++] = {AsView(dsv), pass.depthClear, pass.depth};
    pass.colorClear = 0;
    pass.depthClear = 0;
    for (u32 i = 0; i < count; ++i)
    {
        Resource* r = targets[i].view->resource;
        RequireImage(r, targets[i].view->range, TransferLayout(r, true), VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    FlushBarriers();
    for (u32 i = 0; i < count; ++i)
    {
        const Target& t = targets[i];
        Resource* r = t.view->resource;
        const VkImageSubresourceRange range = RangeOf(r, t.view->range, t.aspects);
        const VkImageLayout layout = TransferLayout(r, true);
        if (t.aspects & VK_IMAGE_ASPECT_COLOR_BIT)
            g_vk.vkCmdClearColorImage(m_cmd, r->image, layout, &t.value.color, 1, &range);
        else
            g_vk.vkCmdClearDepthStencilImage(m_cmd, r->image, layout, &t.value.depthStencil, 1, &range);
    }
    if (count)
        Stat(Device::StatOwnClears, count);
    applied.hazardsDirty = true;
}

// ================================================================================================
// Barriers
// ================================================================================================

namespace
{
// A texture's contents changed outside render target/depth/UAV output (TextureWriteGeneration).
void NoteTextureWrite(Device* device, const Resource* r, VkAccessFlags2 access)
{
    constexpr UINT kOutputs = gvk::BIND_RENDER_TARGET | gvk::BIND_DEPTH_STENCIL | gvk::BIND_UNORDERED_ACCESS;
    if (!(r->bindFlags & kOutputs) && IsWriteAccess(access))
        device->TextureWritten();
}
} // namespace

void Context::RequireImage(Resource* resource, const SubRange& range, VkImageLayout layout, VkPipelineStageFlags2 stages,
    VkAccessFlags2 access)
{
    Resource* r = resource;
    if (!r->image)
        return;
    NoteTextureWrite(m_device, r, access);
    tracker.Require(r, range, layout, stages, access, imageBarriers);
}

void Context::RequireImageAll(Resource* resource, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
    Resource* r = resource;
    if (!r->image)
        return;
    NoteTextureWrite(m_device, r, access);
    tracker.Require(r, WholeRange(r), layout, stages, access, imageBarriers);
}

void Context::RequireBuffer(Resource* resource, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
    if (!resource || !resource->IsBuffer() || resource->Versioned() || !resource->buffer)
        return;
    VkPipelineStageFlags2 src = 0;
    VkAccessFlags2 srcAccess = 0;
    if (!tracker.RequireBuffer(resource, stages, access, src, srcAccess))
        return;
    // One memory barrier for every buffer hazard of the batch.
    memoryBarrier.srcStageMask |= src;
    memoryBarrier.srcAccessMask |= srcAccess;
    memoryBarrier.dstStageMask |= stages;
    memoryBarrier.dstAccessMask |= access;
    memoryBarrierPending = true;
    if (m_deferred && IsWriteAccess(access))
    {
        if (std::find(writtenBuffers.begin(), writtenBuffers.end(), resource) == writtenBuffers.end())
            writtenBuffers.push_back(resource);
    }
}

void Context::Stat(u32 stat, u64 amount)
{
    if (!m_device->stats)
        return;
    m_device->Count(Device::Stat(stat), amount);
    const u32 open = (std::min)(openScopeCount, kOpenScopes);
    m_device->CountScope(open ? openScopes[open - 1].name : "(none)", Device::Stat(stat), amount);
}

void Context::FlushBarriers()
{
    if (!BarriersPending() || !Cmd())
        return;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    if (memoryBarrierPending)
    {
        if (!memoryBarrier.srcStageMask)
            memoryBarrier.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &memoryBarrier;
    }
    dep.imageMemoryBarrierCount = u32(imageBarriers.size());
    dep.pImageMemoryBarriers = imageBarriers.data();
    g_vk.vkCmdPipelineBarrier2(m_cmd, &dep);
    Stat(Device::StatBarriers, imageBarriers.size() + (memoryBarrierPending ? 1 : 0));
    Stat(Device::StatBarrierBatches);
    if (m_device->stats)
    {
        for (const VkImageMemoryBarrier2& b : imageBarriers)
        {
            if (b.oldLayout == b.newLayout)
                continue;
            Stat(Device::StatLayoutChanges);
            if (b.subresourceRange.aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT))
                Stat(Device::StatDepthLayoutChanges);
        }
    }
    imageBarriers.clear();
    memoryBarrier = VkMemoryBarrier2{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memoryBarrierPending = false;
}

// ================================================================================================
// Map / Unmap
// ================================================================================================

namespace
{
void FillMapped(gvk::MappedSubresource* mapped, void* data, u64 rowPitch, u64 depthPitch)
{
    mapped->pData = data;
    mapped->RowPitch = UINT(rowPitch);
    mapped->DepthPitch = UINT(depthPitch);
}

// A new version of a dynamic buffer from the context's heap (frame memory as a fallback).
bool NewVersion(Context& c, Resource* r, UploadAlloc& out)
{
    const VkDeviceSize size = r->byteWidth;
    DynamicHeap* heap = c.dynamicHeap;
    DynamicVersion& view = c.Ahead() ? r->csCurrent : r->current;
    const DynamicVersion old = view;
    // A deferred context retires nothing while it records: its list does when it executes.
    const bool retireHere = !c.IsDeferred() && heap && old.heap == heap;
    if (!heap || !heap->Allocate(size, out, retireHere ? &old.alloc : nullptr))
    {
        heap = nullptr;
        Once("~ dynamic buffer versions fall back to frame memory (out of persistent memory)");
        out = c.upload.Allocate(size, 256, c.Frame());
        if (!out.cpu)
            return false;
    }
    const bool retired = heap && retireHere;
    view.alloc = out;
    view.heap = heap;
    ++view.version;
    if (c.IsDeferred())
        c.NoteRename(r, old);
    else if (!retired && old.heap && old.heap->Retire(old.alloc))
        delete old.heap;
    return true;
}

gvk::Result MapDynamicBuffer(Context& c, Resource* r, UINT sub, gvk::Map type, gvk::MappedSubresource* mapped)
{
    if (sub)
        return gvk::Result::InvalidArgument;
    const u64 size = r->byteWidth;
    if (const u8* cpu = r->Version(c.Ahead()).alloc.cpu; type == gvk::MAP_WRITE_NO_OVERWRITE && cpu)
    {
        FillMapped(mapped, const_cast<u8*>(cpu), size, size);
        return gvk::Result::Ok;
    }
    if (type != gvk::MAP_WRITE_DISCARD && type != gvk::MAP_WRITE_NO_OVERWRITE)
    {
        Once("Map of a dynamic buffer with type %u refused (only DISCARD/NO_OVERWRITE are allowed)", unsigned(type));
        return gvk::Result::InvalidArgument;
    }
    // DISCARD renames: draws recorded so far keep the old version, later ones read the new one.
    UploadAlloc alloc{};
    if (!NewVersion(c, r, alloc))
        return gvk::Result::OutOfMemory;
    FillMapped(mapped, alloc.cpu, size, size);
    return gvk::Result::Ok;
}

gvk::Result MapDynamicTexture(Context& c, Resource* r, UINT sub, gvk::Map type, gvk::MappedSubresource* mapped)
{
    if (type != gvk::MAP_WRITE_DISCARD)
    {
        Once("Map of a dynamic texture with type %u refused (only WRITE_DISCARD is allowed)", unsigned(type));
        return gvk::Result::InvalidArgument;
    }
    if (!r->image || sub >= r->footprints.size())
        return gvk::Result::InvalidArgument;
    const Resource::Footprint& f = r->footprints[sub];
    const VkDeviceSize total = VkDeviceSize(f.depthPitch) * f.depth;
    const UploadAlloc alloc = c.upload.Allocate(total, 16, c.Frame());
    if (!alloc.cpu)
        return gvk::Result::OutOfMemory;
    Context::TextureMap* entry = nullptr;
    for (Context::TextureMap& m : c.textureMaps)
    {
        if (m.resource == r && m.subresource == sub)
        {
            entry = &m;
            break;
        }
    }
    if (!entry)
        entry = &c.textureMaps.emplace_back();
    entry->resource = r;
    entry->subresource = sub;
    entry->alloc = alloc;
    entry->rowPitch = f.rowPitch;
    entry->depthPitch = f.depthPitch;
    FillMapped(mapped, alloc.cpu, f.rowPitch, f.depthPitch);
    return gvk::Result::Ok;
}

gvk::Result MapStaging(Context& c, Resource* r, UINT sub, gvk::Map type, UINT flags, gvk::MappedSubresource* mapped)
{
    if (c.IsDeferred())
    {
        Once("Map of a staging resource on a deferred context refused");
        return gvk::Result::InvalidArgument;
    }
    const bool read = type == gvk::MAP_READ || type == gvk::MAP_READ_WRITE;
    const bool write = type == gvk::MAP_WRITE || type == gvk::MAP_READ_WRITE;
    if ((!read && !write) || (read && !(r->cpuAccess & gvk::CPU_ACCESS_READ)) ||
        (write && !(r->cpuAccess & gvk::CPU_ACCESS_WRITE)))
    {
        Once("Map of a staging resource with type %u refused (CPU access 0x%X)", unsigned(type), r->cpuAccess);
        return gvk::Result::InvalidArgument;
    }
    Device* dev = c.device();
    // A copy into (or out of) the memory recorded but not submitted reaches the GPU first.
    if (r->gpuWritePending)
    {
        c.Stat(Device::StatMapSubmits);
        c.Submit();
    }
    if (r->lastGpuWrite && !dev->timeline.IsComplete(dev->vk, r->lastGpuWrite))
    {
        if (flags & gvk::MAP_FLAG_DO_NOT_WAIT)
            return gvk::Result::StillDrawing;
        c.Stat(Device::StatMapWaits);
        if (!dev->WaitFor(dev->timeline, r->lastGpuWrite))
            return gvk::Result::DeviceLost;
    }
    const Allocation& memory = r->IsBuffer() ? r->memory : r->linearMemory;
    if (!memory.cpu)
        return gvk::Result::InvalidArgument;
    if (read && !dev->memory.IsCoherent(memory.type))
    {
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = memory.memory;
        range.offset = memory.offset & ~VkDeviceSize(dev->limits.nonCoherentAtomSize - 1);
        range.size = VK_WHOLE_SIZE;
        g_vk.vkInvalidateMappedMemoryRanges(dev->vk, 1, &range);
    }
    if (r->IsBuffer())
    {
        FillMapped(mapped, memory.cpu, r->byteWidth, r->byteWidth);
        return gvk::Result::Ok;
    }
    if (sub >= r->footprints.size())
        return gvk::Result::InvalidArgument;
    const Resource::Footprint& f = r->footprints[sub];
    FillMapped(mapped, memory.cpu + f.offset, f.rowPitch, f.depthPitch);
    return gvk::Result::Ok;
}
} // namespace

gvk::Result Context::Map(gvk::Resource* resource, UINT subresource, gvk::Map type, UINT flags,
    gvk::MappedSubresource* mapped)
{
    if (mapped)
        *mapped = {};
    if (!resource || !mapped)
        return gvk::Result::InvalidArgument;
    Stat(Device::StatMaps);
    try
    {
        Resource* r = Resource::From(resource);
        if (!r)
            return gvk::Result::InvalidArgument;
        if (r->usage == gvk::USAGE_DYNAMIC)
        {
            if (m_deferred && type != gvk::MAP_WRITE_DISCARD && !(r->IsBuffer() && type == gvk::MAP_WRITE_NO_OVERWRITE))
                return gvk::Result::InvalidArgument;
            return r->IsBuffer() ? MapDynamicBuffer(*this, r, subresource, type, mapped)
                                 : MapDynamicTexture(*this, r, subresource, type, mapped);
        }
        if (r->usage == gvk::USAGE_STAGING)
            return MapStaging(*this, r, subresource, type, flags, mapped);
        Once("Map of a resource with usage %u refused (not DYNAMIC or STAGING)", unsigned(r->usage));
        return gvk::Result::InvalidArgument;
    }
    catch (const std::bad_alloc&)
    {
        return gvk::Result::OutOfMemory;
    }
}

void Context::Unmap(gvk::Resource* resource, UINT subresource)
{
    Resource* r = Resource::From(resource);
    if (!r || r->usage != gvk::USAGE_DYNAMIC || r->IsBuffer())
        return;
    for (size_t i = 0; i < textureMaps.size(); ++i)
    {
        TextureMap& m = textureMaps[i];
        if (m.resource != r || m.subresource != subresource)
            continue;
        const TextureMap entry = m;
        textureMaps[i] = textureMaps.back();
        textureMaps.pop_back();
        UploadMappedTexture(r, entry.subresource, entry.alloc);
        return;
    }
}

void Context::UploadMappedTexture(Resource* r, u32 subresource, const UploadAlloc& alloc)
{
    if (subresource >= r->footprints.size() || !Cmd())
        return;
    EndRendering();
    FlushPassLoads();
    const SubRange range = RangeOfSub(r, subresource);
    RequireImage(r, range, TransferLayout(r, true), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    FlushBarriers();
    const Resource::Footprint& f = r->footprints[subresource];
    const FormatInfo& fmt = Format(r->format);
    VkBufferImageCopy region{};
    region.bufferOffset = alloc.offset;
    region.bufferRowLength = f.rowPitch / (fmt.blockBytes ? fmt.blockBytes : 4) * fmt.blockWidth;
    region.bufferImageHeight = f.rows * fmt.blockWidth;
    region.imageSubresource = {r->aspect, range.firstMip,
        r->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D ? 0u : range.firstLayer, 1};
    region.imageExtent = {f.width, f.height, f.depth};
    g_vk.vkCmdCopyBufferToImage(m_cmd, alloc.buffer, r->image, TransferLayout(r, true), 1, &region);
    applied.hazardsDirty = true;
}

// ================================================================================================
// Copies
// ================================================================================================

namespace
{
// Where a buffer's bytes are for a copy.
struct BufferBytes
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
};

BufferBytes BytesOf(const Context& c, Resource* r)
{
    const bool ahead = c.Ahead();
    return {r->BufferHandle(ahead), r->BufferBase(ahead)};
}

// Copies go outside a rendering, after the clears they may depend on.
bool PrepareTransfer(Context& c)
{
    if (c.device()->lost || !c.Cmd())
        return false;
    c.EndRendering();
    c.FlushPassLoads();
    return true;
}

void NoteWrite(Context& c)
{
    c.applied.hazardsDirty = true;
}

void CopyBufferBytes(Context& c, Resource* d, VkDeviceSize dstOffset, Resource* s, VkDeviceSize srcOffset, VkDeviceSize size)
{
    if (!size)
        return;
    if (d->Versioned())
    {
        // A copy into a dynamic buffer is a GPU write Direct3D 11 forbids.
        Once("~ a GPU copy into a dynamic buffer was skipped");
        return;
    }
    const BufferBytes src = BytesOf(c, s);
    const BufferBytes dst = BytesOf(c, d);
    if (!src.buffer || !dst.buffer)
        return;
    c.RequireBuffer(s, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    d->gpuWritten = true;
    c.RequireBuffer(d, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    c.FlushBarriers();
    const VkBufferCopy region{src.offset + srcOffset, dst.offset + dstOffset, size};
    g_vk.vkCmdCopyBuffer(c.Cmd(), src.buffer, dst.buffer, 1, &region);
    if (d->usage == gvk::USAGE_STAGING && !d->gpuWritePending)
    {
        d->gpuWritePending = true;
        AddRefResource(d);
        c.pendingReadback.push_back(d);
    }
    NoteWrite(c);
}

// Extent of a mip, in texels.
VkExtent3D MipExtent(const Resource* r, u32 mip)
{
    return {(std::max)(1u, r->width >> mip), (std::max)(1u, r->height >> mip), (std::max)(1u, r->depth >> mip)};
}

// One subresource region between images, staging footprints or both.
void CopyRegion(Context& c, Resource* d, u32 dstSub, u32 dx, u32 dy, u32 dz, Resource* s, u32 srcSub, const gvk::Box* box)
{
    const u32 srcMip = srcSub % s->mipLevels, srcLayer = srcSub / s->mipLevels;
    const u32 dstMip = dstSub % d->mipLevels, dstLayer = dstSub / d->mipLevels;
    const VkExtent3D srcExtent = MipExtent(s, srcMip);
    VkOffset3D srcOffset{0, 0, 0};
    VkExtent3D extent = srcExtent;
    if (box)
    {
        if (box->right <= box->left || box->bottom <= box->top || box->back <= box->front)
            return;
        srcOffset = {i32(box->left), i32(box->top), i32(box->front)};
        extent = {box->right - box->left, box->bottom - box->top, box->back - box->front};
    }
    const VkExtent3D dstExtent = MipExtent(d, dstMip);
    // Direct3D 11 clips nothing: a region outside either subresource is invalid and skipped.
    if (u64(srcOffset.x) + extent.width > srcExtent.width || u64(srcOffset.y) + extent.height > srcExtent.height ||
        u64(srcOffset.z) + extent.depth > srcExtent.depth || u64(dx) + extent.width > dstExtent.width + 3 ||
        u64(dy) + extent.height > dstExtent.height + 3)
    {
        Once("~ a copy region outside its subresource was skipped");
        return;
    }
    // Block-compressed regions may end at the mip's edge with a partial block.
    extent.width = (std::min)(extent.width, dstExtent.width - (std::min)(dx, dstExtent.width));
    extent.height = (std::min)(extent.height, dstExtent.height - (std::min)(dy, dstExtent.height));
    const bool src3D = s->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D;
    const bool dst3D = d->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D;
    const VkCommandBuffer cmd = c.Cmd();

    const bool srcLinear = !s->image && s->linear;
    const bool dstLinear = !d->image && d->linear;
    if (srcLinear && dstLinear)
    {
        Once("~ a copy between two staging textures was skipped");
        return;
    }
    const SubRange srcRange{srcMip, 1, src3D ? 0 : srcLayer, 1};
    const SubRange dstRange{dstMip, 1, dst3D ? 0 : dstLayer, 1};
    if (!srcLinear)
        c.RequireImage(s, srcRange, Context::TransferLayout(s, false), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (!dstLinear)
        c.RequireImage(d, dstRange, Context::TransferLayout(d, true), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    c.FlushBarriers();

    auto footprintRegion = [&](Resource* staged, u32 sub, VkImageAspectFlags aspect, u32 mip, u32 layer, bool is3D,
                               VkOffset3D imageOffset, VkOffset3D bufferTexel) {
        const Resource::Footprint& f = staged->footprints[sub];
        const FormatInfo& fmt = Format(staged->format);
        const u32 blockBytes = fmt.blockBytes ? fmt.blockBytes : 4;
        VkBufferImageCopy region{};
        region.bufferOffset = f.offset + VkDeviceSize(bufferTexel.z) * f.depthPitch +
            VkDeviceSize(bufferTexel.y / fmt.blockWidth) * f.rowPitch + VkDeviceSize(bufferTexel.x / fmt.blockWidth) * blockBytes;
        region.bufferRowLength = f.rowPitch / blockBytes * fmt.blockWidth;
        region.bufferImageHeight = f.rows * fmt.blockWidth;
        region.imageSubresource = {aspect, mip, is3D ? 0u : layer, 1};
        region.imageOffset = imageOffset;
        region.imageExtent = extent;
        return region;
    };
    if (dstLinear)
    {
        // Image -> staging footprint (readback).
        VkImageAspectFlags aspect = s->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : s->aspect;
        const VkBufferImageCopy region = footprintRegion(d, dstSub, aspect, srcMip, srcLayer, src3D, srcOffset,
            {i32(dx), i32(dy), i32(dz)});
        g_vk.vkCmdCopyImageToBuffer(cmd, s->image, Context::TransferLayout(s, false), d->linear, 1, &region);
        if (!d->gpuWritePending)
        {
            d->gpuWritePending = true;
            AddRefResource(d);
            c.pendingReadback.push_back(d);
        }
    }
    else if (srcLinear)
    {
        VkImageAspectFlags aspect = d->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : d->aspect;
        const VkBufferImageCopy region = footprintRegion(s, srcSub, aspect, dstMip, dstLayer, dst3D,
            {i32(dx), i32(dy), i32(dz)}, srcOffset);
        g_vk.vkCmdCopyBufferToImage(cmd, s->linear, d->image, Context::TransferLayout(d, true), 1, &region);
    }
    else if ((s->aspect & VK_IMAGE_ASPECT_COLOR_BIT) != (d->aspect & VK_IMAGE_ASPECT_COLOR_BIT))
    {
        // Depth <-> colour: Vulkan copies images of one kind only; through a buffer then.
        const FormatInfo& fmt = Format(s->format);
        const u32 texel = fmt.blockBytes ? fmt.blockBytes : 4;
        const VkDeviceSize bytes = VkDeviceSize(extent.width) * extent.height * extent.depth * texel;
        const UploadAlloc scratch = c.upload.Allocate(bytes, 16, c.Frame());
        if (!scratch.buffer)
            return;
        VkBufferImageCopy region{};
        region.bufferOffset = scratch.offset;
        region.imageSubresource = {s->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : s->aspect,
            srcMip, src3D ? 0u : srcLayer, 1};
        region.imageOffset = srcOffset;
        region.imageExtent = extent;
        g_vk.vkCmdCopyImageToBuffer(cmd, s->image, Context::TransferLayout(s, false), scratch.buffer, 1, &region);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        g_vk.vkCmdPipelineBarrier2(cmd, &dep);
        region.imageSubresource = {d->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : d->aspect,
            dstMip, dst3D ? 0u : dstLayer, 1};
        region.imageOffset = {i32(dx), i32(dy), i32(dz)};
        g_vk.vkCmdCopyBufferToImage(cmd, scratch.buffer, d->image, Context::TransferLayout(d, true), 1, &region);
    }
    else
    {
        VkImageCopy region{};
        region.srcSubresource = {s->aspect, srcMip, src3D ? 0u : srcLayer, 1};
        region.srcOffset = srcOffset;
        region.dstSubresource = {d->aspect, dstMip, dst3D ? 0u : dstLayer, 1};
        region.dstOffset = {i32(dx), i32(dy), i32(dz)};
        region.extent = extent;
        // A 2D slice of a 3D image is one depth layer of the other.
        if (src3D != dst3D)
            region.extent.depth = 1;
        g_vk.vkCmdCopyImage(cmd, s->image, Context::TransferLayout(s, false), d->image, Context::TransferLayout(d, true), 1,
            &region);
    }
    NoteWrite(c);
}
} // namespace

void Context::CopyResource(gvk::Resource* dst, gvk::Resource* src)
{
    if (!dst || !src || dst == src)
        return;
    Resource* d = Resource::From(dst);
    Resource* s = Resource::From(src);
    if (!d || !s || d->dimension != s->dimension || !PrepareTransfer(*this))
        return;
    if (d->IsBuffer())
    {
        CopyBufferBytes(*this, d, 0, s, 0, (std::min)(d->byteWidth, s->byteWidth));
        return;
    }
    if (d->mipLevels != s->mipLevels || d->arraySize != s->arraySize || d->samples != s->samples)
    {
        Once("~ CopyResource between textures of different shape was skipped");
        return;
    }
    for (u32 sub = 0; sub < SubCountOf(d); ++sub)
        CopyRegion(*this, d, sub, 0, 0, 0, s, sub, nullptr);
}

void Context::CopySubresourceRegion(gvk::Resource* dst, UINT dstSub, UINT x, UINT y, UINT z,
    gvk::Resource* src, UINT srcSub, const gvk::Box* box)
{
    if (!dst || !src)
        return;
    Resource* d = Resource::From(dst);
    Resource* s = Resource::From(src);
    if (!d || !s || d->IsBuffer() != s->IsBuffer() || !PrepareTransfer(*this))
        return;
    if (d->IsBuffer())
    {
        const UINT from = box ? box->left : 0;
        const UINT to = box ? box->right : UINT(s->byteWidth);
        if (to <= from || to > s->byteWidth || u64(x) + (to - from) > d->byteWidth)
            return;
        CopyBufferBytes(*this, d, x, s, from, to - from);
        return;
    }
    if (dstSub >= SubCountOf(d) || srcSub >= SubCountOf(s))
        return;
    CopyRegion(*this, d, dstSub, x, y, z, s, srcSub, box);
}

bool WriteFrameConstants(UploadAllocator& upload, u64 frame, const void* data, UINT bytes, gvk::Constants& out)
{
    out = {};
    const UploadAlloc alloc = upload.Allocate(bytes, 256, frame); // the largest offset alignment of a constant buffer
    if (!alloc.cpu)
        return false;
    std::memcpy(alloc.cpu, data, bytes);
    out = {std::bit_cast<UINT64>(alloc.buffer), UINT(alloc.offset), bytes};
    return true;
}

bool StageImageUpload(Resource* d, UINT dstSub, const gvk::Box* box, const void* data, UINT rowPitch, UINT depthPitch,
    UploadAllocator& upload, u64 frame, ImageUpload& out)
{
    if (!d->image || dstSub >= SubCountOf(d))
        return false;
    const u32 mip = dstSub % d->mipLevels, layer = dstSub / d->mipLevels;
    const VkExtent3D mipExtent = MipExtent(d, mip);
    VkOffset3D offset{0, 0, 0};
    VkExtent3D extent = mipExtent;
    if (box)
    {
        if (box->right <= box->left || box->bottom <= box->top || box->back <= box->front)
            return false;
        offset = {i32(box->left), i32(box->top), i32(box->front)};
        extent = {box->right - box->left, box->bottom - box->top, box->back - box->front};
    }
    const FormatInfo& fmt = Format(d->format);
    const u32 blockBytes = fmt.blockBytes ? fmt.blockBytes : 4;
    const u32 blocksX = (extent.width + fmt.blockWidth - 1) / fmt.blockWidth;
    const u32 blocksY = (extent.height + fmt.blockWidth - 1) / fmt.blockWidth;
    const VkDeviceSize row = VkDeviceSize(blocksX) * blockBytes;
    const VkDeviceSize slice = row * blocksY;
    const UploadAlloc staging = upload.Allocate(slice * extent.depth, std::lcm(VkDeviceSize(blockBytes), VkDeviceSize(16)), frame);
    if (!staging.cpu)
        return false;
    const u8* src = static_cast<const u8*>(data);
    if (row == rowPitch && (extent.depth == 1 || slice == depthPitch))
        std::memcpy(staging.cpu, src, size_t(slice * extent.depth));
    else
    {
        for (u32 zz = 0; zz < extent.depth; ++zz)
        {
            for (u32 yy = 0; yy < blocksY; ++yy)
                std::memcpy(staging.cpu + zz * slice + yy * row, src + VkDeviceSize(zz) * depthPitch + VkDeviceSize(yy) * rowPitch,
                    size_t(row));
        }
    }
    out.mip = mip;
    out.layer = layer;
    out.offset = offset;
    out.extent = {(std::min)(extent.width, mipExtent.width - u32(offset.x)),
        (std::min)(extent.height, mipExtent.height - u32(offset.y)), extent.depth};
    out.staging = staging;
    return true;
}

void Context::UploadImage(Resource* d, const ImageUpload& u)
{
    if (!PrepareTransfer(*this))
        return;
    const bool is3D = d->dimension == gvk::RESOURCE_DIMENSION_TEXTURE3D;
    RequireImage(d, SubRange{u.mip, 1, is3D ? 0u : u.layer, 1}, TransferLayout(d, true), VK_PIPELINE_STAGE_2_COPY_BIT,
        VK_ACCESS_2_TRANSFER_WRITE_BIT);
    FlushBarriers();
    VkBufferImageCopy region{};
    region.bufferOffset = u.staging.offset;
    region.imageSubresource = {d->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : d->aspect,
        u.mip, is3D ? 0u : u.layer, 1};
    region.imageOffset = u.offset;
    region.imageExtent = u.extent;
    g_vk.vkCmdCopyBufferToImage(m_cmd, u.staging.buffer, d->image, TransferLayout(d, true), 1, &region);
    NoteWrite(*this);
}

void Context::UploadBuffer(Resource* d, VkDeviceSize from, VkDeviceSize size, const UploadAlloc& staging)
{
    if (!size || d->Versioned() || !PrepareTransfer(*this))
        return;
    d->gpuWritten = true;
    RequireBuffer(d, VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    FlushBarriers();
    const BufferBytes bytes = BytesOf(*this, d);
    const VkBufferCopy region{staging.offset, bytes.offset + from, size};
    g_vk.vkCmdCopyBuffer(m_cmd, staging.buffer, bytes.buffer, 1, &region);
    NoteWrite(*this);
}

void Context::SetVersion(Resource* r, const UploadAlloc& alloc, DynamicHeap* heap)
{
    const DynamicVersion old = r->current;
    r->current.alloc = alloc;
    r->current.heap = heap;
    ++r->current.version;
    if (!old.heap)
        return;
    // Retired in batches at the end of a stream chunk: one lock of the heap for many versions.
    try
    {
        retiring.push_back({old.heap, old.alloc});
    }
    catch (...)
    {
        if (old.heap->Retire(old.alloc))
            delete old.heap;
    }
}

void Context::NoteRename(Resource* r, const DynamicVersion& old)
{
    try
    {
        // Ahead of the recording thread the version the list found is still that thread's until the list executes
        // (SetVersion retires it there). A version the list made itself has no reader but the list.
        if (Ahead() && r->csRenamedIn != listSerial)
        {
            renamed.push_back(r);
            ComOf(r)->AddRef();
            r->csRenamedIn = listSerial;
        }
        else if (old.heap)
            listRetired.push_back({old.heap, old.alloc});
    }
    catch (const std::bad_alloc&)
    {
        // The old version is lost to its heap; nothing reads freed memory.
    }
}

void Context::HarvestVersions(std::vector<CommandList::Rename>& renames,
    std::vector<std::pair<DynamicHeap*, UploadAlloc>>& retired)
{
    // A buffer two contexts renamed in turn is listed twice: one entry takes its last version.
    std::sort(renamed.begin(), renamed.end());
    Resource* last = nullptr;
    for (Resource* r : renamed)
    {
        if (r == last)
        {
            ReleaseResource(r);
            continue;
        }
        last = r;
        renames.push_back({r, r->csCurrent.alloc, r->csCurrent.heap});
    }
    renamed.clear();
    retired.swap(listRetired);
    listSerial = m_device->listSerials.fetch_add(1, std::memory_order_relaxed);
}

void Context::FlushRetired()
{
    if (retiring.empty())
        return;
    // Nearly always one heap: runs of the same heap go in one call.
    size_t first = 0;
    while (first < retiring.size())
    {
        DynamicHeap* heap = retiring[first].first;
        size_t last = first + 1;
        while (last < retiring.size() && retiring[last].first == heap)
            ++last;
        if (heap->RetireMany(retiring.data() + first, last - first))
            delete heap;
        first = last;
    }
    retiring.clear();
}

void Context::UpdateSubresource(gvk::Resource* dst, UINT dstSub, const gvk::Box* box, const void* data,
    UINT rowPitch, UINT depthPitch)
{
    if (!dst || !data)
        return;
    Resource* d = Resource::From(dst);
    if (!d || d->usage == gvk::USAGE_IMMUTABLE)
        return;
    try
    {
        if (d->IsBuffer())
        {
            const UINT from = box ? box->left : 0;
            const UINT to = box ? box->right : UINT(d->byteWidth);
            if (to <= from || to > d->byteWidth)
                return;
            if (d->usage == gvk::USAGE_DYNAMIC || !PrepareTransfer(*this))
                return;
            const VkDeviceSize size = to - from;
            if (size <= 65536 && !(from & 3) && !(size & 3))
            {
                d->gpuWritten = true;
                // vkCmdUpdateBuffer runs at the clear stage, the staged copy at the copy stage.
                RequireBuffer(d, VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                FlushBarriers();
                const BufferBytes bytes = BytesOf(*this, d);
                g_vk.vkCmdUpdateBuffer(m_cmd, bytes.buffer, bytes.offset + from, size, data);
                NoteWrite(*this);
                return;
            }
            const UploadAlloc staging = upload.Allocate(size, 16, Frame());
            if (!staging.cpu)
                return;
            std::memcpy(staging.cpu, static_cast<const u8*>(data), size_t(size));
            UploadBuffer(d, from, size, staging);
            return;
        }
        ImageUpload u;
        if (StageImageUpload(d, dstSub, box, data, rowPitch, depthPitch, upload, Frame(), u))
            UploadImage(d, u);
    }
    catch (const std::bad_alloc&)
    {
        Once("out of memory in UpdateSubresource");
    }
}

// ================================================================================================
// Clears
// ================================================================================================

namespace
{
// A clear of one image on its own, outside any rendering.
void ClearImage(Context& c, View* v, VkImageAspectFlags aspects, const VkClearValue& value)
{
    c.EndRendering();
    Resource* r = v->resource;
    const VkImageLayout layout = Context::TransferLayout(r, true);
    c.RequireImage(r, v->range, layout, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    c.FlushBarriers();
    const VkImageSubresourceRange range = RangeOf(r, v->range, aspects);
    if (aspects & VK_IMAGE_ASPECT_COLOR_BIT)
        g_vk.vkCmdClearColorImage(c.Cmd(), r->image, layout, &value.color, 1, &range);
    else
        g_vk.vkCmdClearDepthStencilImage(c.Cmd(), r->image, layout, &value.depthStencil, 1, &range);
    c.Stat(Device::StatOwnClears);
    c.applied.hazardsDirty = true;
}

// The open pass still clears an attachment of `r` at its first begin: a clear of another view of it goes after.
bool PassClears(const Context& c, const Resource* r)
{
    for (u32 i = 0; i < c.numRTVs; ++i)
    {
        if ((c.pass.colorClear >> i & 1) && c.rtvs[i] && AsView(c.rtvs[i])->resource == r)
            return true;
    }
    for (u32 k = 0; k < c.keptCount; ++k)
    {
        if (c.keptClears[k].view->resource == r)
            return true;
    }
    return c.pass.depthClear && c.dsv && AsView(c.dsv)->resource == r;
}
} // namespace

void Context::ClearView(gvk::RenderTargetView* rtv, const FLOAT color[4])
{
    if (!rtv || !color || !Cmd())
        return;
    View* v = AsView(rtv);
    Resource* r = v->resource;
    const VkFormat format = v->viewInfo.format ? v->viewInfo.format : r->imageInfo.format;
    const VkClearValue value{.color = ColorValue(format, color)};
    for (u32 i = 0; i < numRTVs; ++i)
    {
        if (rtvs[i] != rtv)
            continue;
        // An attachment of the open pass: cleared in its rendering, or by the load operation of its first begin.
        if (m_rendering && !m_targetsDirty)
        {
            VkClearAttachment a{VK_IMAGE_ASPECT_COLOR_BIT, i, value};
            const VkClearRect rect{{{0, 0}, {m_renderingKey.width, m_renderingKey.height}}, 0, m_renderingKey.layers};
            g_vk.vkCmdClearAttachments(m_cmd, 1, &a, 1, &rect);
            Stat(Device::StatOwnClears);
            return;
        }
        pass.colorClear |= 1u << i;
        pass.colorDiscard &= ~(1u << i);
        pass.color[i] = value;
        return;
    }
    if (PassClears(*this, r))
        FlushPassLoads();
    ClearImage(*this, v, VK_IMAGE_ASPECT_COLOR_BIT, value);
}

void Context::ClearView(gvk::DepthStencilView* dsvIn, UINT flags, FLOAT depthValue, UINT8 stencil)
{
    if (!dsvIn || !Cmd())
        return;
    View* v = AsView(dsvIn);
    Resource* r = v->resource;
    VkImageAspectFlags aspects = 0;
    if ((flags & gvk::CLEAR_DEPTH) && (r->aspect & VK_IMAGE_ASPECT_DEPTH_BIT))
        aspects |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if ((flags & gvk::CLEAR_STENCIL) && (r->aspect & VK_IMAGE_ASPECT_STENCIL_BIT))
        aspects |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (!aspects)
        return;
    VkClearValue value{};
    value.depthStencil = {std::clamp(depthValue, 0.f, 1.f), stencil};
    if (dsv == dsvIn)
    {
        if (m_rendering && !m_targetsDirty)
        {
            VkClearAttachment a{aspects, 0, value};
            const VkClearRect rect{{{0, 0}, {m_renderingKey.width, m_renderingKey.height}}, 0, m_renderingKey.layers};
            g_vk.vkCmdClearAttachments(m_cmd, 1, &a, 1, &rect);
            Stat(Device::StatOwnClears);
            return;
        }
        // A second clear of the same view merges (depth of one, stencil of the other).
        if (aspects & VK_IMAGE_ASPECT_DEPTH_BIT)
            pass.depth.depthStencil.depth = value.depthStencil.depth;
        if (aspects & VK_IMAGE_ASPECT_STENCIL_BIT)
            pass.depth.depthStencil.stencil = value.depthStencil.stencil;
        pass.depthClear |= aspects;
        pass.depthDiscard &= ~aspects;
        return;
    }
    if (PassClears(*this, r))
        FlushPassLoads();
    ClearImage(*this, v, aspects, value);
}

namespace
{
void ClearUav(Context& c, gvk::UnorderedAccessView* uav, const UINT* uints, const FLOAT* floats)
{
    if (!uav || !PrepareTransfer(c))
        return;
    View* v = AsView(uav);
    Resource* r = v->resource;
    const VkCommandBuffer cmd = c.Cmd();
    if (r->IsBuffer())
    {
        // Buffers fill with a 32-bit pattern: the first value (raw, structured and R32 views).
        const u32 bytes = v->structured ? 4 : Format(v->format).blockBytes;
        if (bytes != 4)
        {
            Once("~ a UAV clear of a non-32-bit buffer view was skipped");
            return;
        }
        r->gpuWritten = true;
        c.RequireBuffer(r, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        c.FlushBarriers();
        const u32 pattern = uints ? uints[0] : std::bit_cast<u32>(floats[0]);
        const bool ahead = c.Ahead();
        g_vk.vkCmdFillBuffer(cmd, r->BufferHandle(ahead), r->BufferBase(ahead) + v->bufferOffset, v->bufferRange, pattern);
        NoteWrite(c);
        return;
    }
    c.RequireImage(r, v->range, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    c.FlushBarriers();
    const VkFormat format = v->viewInfo.format;
    VkClearColorValue value{};
    if (uints)
    {
        if (IsIntegerFormat(format))
            std::memcpy(value.uint32, uints, sizeof(u32) * 4);
        else
        {
            // Direct3D 11 writes the low bits of each value: for normalized formats the largest code is 1.0.
            for (u32 i = 0; i < 4; ++i)
                value.float32[i] = float(uints[i] & 0xFF) / 255.f;
        }
    }
    else
        std::memcpy(value.float32, floats, sizeof(float) * 4);
    const VkImageSubresourceRange range = RangeOf(r, v->range, VK_IMAGE_ASPECT_COLOR_BIT);
    g_vk.vkCmdClearColorImage(cmd, r->image, VK_IMAGE_LAYOUT_GENERAL, &value, 1, &range);
    NoteWrite(c);
}
} // namespace

void Context::ClearUnorderedAccessViewUint(gvk::UnorderedAccessView* uav, const UINT values[4])
{
    if (values)
        ClearUav(*this, uav, values, nullptr);
}

void Context::ClearUnorderedAccessViewFloat(gvk::UnorderedAccessView* uav, const FLOAT values[4])
{
    if (values)
        ClearUav(*this, uav, nullptr, values);
}

// ================================================================================================
// Mips, resolves
// ================================================================================================

void Context::ResolveSubresource(gvk::Resource* dst, UINT dstSub, gvk::Resource* src, UINT srcSub, gvk::Format)
{
    if (!dst || !src || !PrepareTransfer(*this))
        return;
    Resource* d = Resource::From(dst);
    Resource* s = Resource::From(src);
    if (!d || !s || !d->image || !s->image || s->samples < 2 || d->samples != 1)
        return;
    if (d->imageInfo.format != s->imageInfo.format)
    {
        Once("~ a resolve between images of different formats was skipped");
        return;
    }
    const SubRange srcRange = RangeOfSub(s, srcSub);
    const SubRange dstRange = RangeOfSub(d, dstSub);
    RequireImage(s, srcRange, TransferLayout(s, false), VK_PIPELINE_STAGE_2_RESOLVE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    RequireImage(d, dstRange, TransferLayout(d, true), VK_PIPELINE_STAGE_2_RESOLVE_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    FlushBarriers();
    VkImageResolve region{};
    region.srcSubresource = {s->aspect, srcRange.firstMip, srcRange.firstLayer, 1};
    region.dstSubresource = {d->aspect, dstRange.firstMip, dstRange.firstLayer, 1};
    region.extent = MipExtent(d, dstRange.firstMip);
    g_vk.vkCmdResolveImage(m_cmd, s->image, TransferLayout(s, false), d->image, TransferLayout(d, true), 1, &region);
    NoteWrite(*this);
}

// ================================================================================================
// Queries
// ================================================================================================

void Context::Begin(gvk::Asynchronous* async)
{
    if (!async)
        return;
    if (m_deferred)
    {
        Once("queries on deferred contexts are not supported; Begin ignored");
        return;
    }
    Query* q = AsQuery(async);
    const gvk::QueryType type = q->m_desc.Query;
    if (IsCounter(type))
    {
        if (q->active)
            return;
        if (type == gvk::QUERY_PIPELINE_STATISTICS)
            m_device->statisticsFrame.store(m_device->frame.load(std::memory_order_relaxed), std::memory_order_relaxed);
        // The previous run's slots may still be written by the GPU: fresh ones.
        q->FreeSlots();
        q->slot = m_device->queryPools.Allocate(PoolType(type));
        if (!q->slot.pool)
            return;
        try
        {
            activeQueries.push_back(q);
        }
        catch (...)
        {
            return;
        }
        q->AddRef();
        q->active = true;
        q->begun = false;
        q->slotUsed = false;
        q->value = ~0ull;
        // Begun in Vulkan inside a rendering (a query must end in the rendering it began in).
        if (m_rendering)
            ResumeQueries();
    }
    else if (type == gvk::QUERY_TIMESTAMP_DISJOINT)
    {
        q->active = true;
        q->value = ~0ull;
    }
}

void Context::End(gvk::Asynchronous* async)
{
    if (!async)
        return;
    if (m_deferred)
    {
        Once("queries on deferred contexts are not supported; End ignored");
        return;
    }
    Query* q = AsQuery(async);
    const gvk::QueryType type = q->m_desc.Query;
    if (IsCounter(type))
    {
        if (!q->active)
            return;
        if (q->begun && Cmd())
        {
            g_vk.vkCmdEndQuery(m_cmd, q->slot.pool, q->slot.index);
            q->begun = false;
        }
        const auto it = std::find(activeQueries.begin(), activeQueries.end(), q);
        if (it != activeQueries.end())
        {
            activeQueries.erase(it);
            q->Release();
        }
    }
    else if (type == gvk::QUERY_TIMESTAMP)
    {
        if (!Cmd())
            return;
        q->FreeSlots();
        q->slot = m_device->queryPools.Allocate(VK_QUERY_TYPE_TIMESTAMP);
        if (!q->slot.pool)
            return;
        g_vk.vkCmdWriteTimestamp2(m_cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q->slot.pool, q->slot.index);
        q->slotUsed = true;
    }
    else if (type != gvk::QUERY_EVENT && type != gvk::QUERY_TIMESTAMP_DISJOINT)
        Once("query type %u records nothing; its data reads as zeros", unsigned(type));
    q->active = false;
    try
    {
        endedQueries.push_back(q);
        q->AddRef();
        q->value = 0;
    }
    catch (...)
    {
        q->value = m_device->timeline.NextValue();
    }
    // An event marks this point of the frame: the engine's CPU/GPU throttle waits for the one it ended a
    // frame earlier. Its own submission keeps a frame of overlap.
    if (type == gvk::QUERY_EVENT)
        Submit();
}

gvk::Result Context::GetData(gvk::Asynchronous* async, void* data, UINT size, UINT flags)
{
    if (!async)
        return gvk::Result::InvalidArgument;
    if (m_deferred)
        return gvk::Result::InvalidCall;
    Query* q = AsQuery(async);
    const UINT expected = q->GetDataSize();
    if (data ? size != expected : size != 0)
        return gvk::Result::InvalidArgument;
    if (m_device->lost)
        return gvk::Result::DeviceLost;
    if (q->value == ~0ull || q->active)
        return gvk::Result::InvalidCall;
    if (!q->value)
    {
        if (flags & gvk::ASYNC_GETDATA_DONOTFLUSH)
            return gvk::Result::NotReady;
        Stat(Device::StatQuerySubmits);
        Submit();
        if (!q->value || q->value == ~0ull)
        {
            Stat(Device::StatQueryNotReady);
            return gvk::Result::NotReady;
        }
    }
    return ReadQueryResult(m_device, q, data, size);
}

gvk::Result ReadQueryResult(Device* device, Query* q, void* data, UINT size)
{
    // One value a slot, a statistics query's eleven.
    constexpr size_t kValues = sizeof(gvk::QueryDataPipelineStatistics) / sizeof(u64);
    const size_t values = q->m_desc.Query == gvk::QUERY_PIPELINE_STATISTICS ? kValues : 1;
    // Counters and timestamps are ready once the GPU has passed the query itself (as Direct3D 11 drivers report
    // them), not when its whole submission ends: the engine polls the last frame's light queries early in the next
    // frame, and a wait for that frame's end would run the CPU and the GPU in turn.
    auto written = [&] {
        const gvk::QueryType type = q->m_desc.Query;
        if (!IsCounter(type) && type != gvk::QUERY_TIMESTAMP)
            return false;
        auto done = [&](const QueryPoolSet::Slot& slot) {
            u64 answer[kValues + 1] = {};
            g_vk.vkGetQueryPoolResults(device->vk, slot.pool, slot.index, 1, sizeof(answer), answer, sizeof(answer),
                VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
            return answer[values] != 0;
        };
        if (q->slotUsed && q->slot.pool && !done(q->slot))
            return false;
        for (const QueryPoolSet::Slot& part : q->parts)
        {
            if (part.pool && !done(part))
                return false;
        }
        return true;
    };
    if (!device->timeline.IsComplete(device->vk, q->value) && !written())
    {
        device->Count(Device::StatQueryNotReady);
        return gvk::Result::NotReady;
    }
    if (!data)
        return gvk::Result::Ok;

    u64 sums[kValues] = {};
    auto read = [&](const QueryPoolSet::Slot& slot) {
        u64 part[kValues] = {};
        if (slot.pool &&
            g_vk.vkGetQueryPoolResults(device->vk, slot.pool, slot.index, 1, sizeof(part), part, sizeof(part),
                VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
        {
            for (size_t i = 0; i < values; ++i)
                sums[i] += part[i];
        }
    };
    if (q->slotUsed)
        read(q->slot);
    for (const QueryPoolSet::Slot& part : q->parts)
        read(part);
    switch (q->m_desc.Query)
    {
    // Ticks of timestampPeriod ns; the disjoint query reports the matching frequency.
    case gvk::QUERY_TIMESTAMP:
    case gvk::QUERY_PIPELINE_STATISTICS: std::memcpy(data, sums, size); break;
    case gvk::QUERY_TIMESTAMP_DISJOINT:
    {
        gvk::QueryDataTimestampDisjoint disjoint{};
        const double period = device->limits.timestampPeriod > 0.f ? double(device->limits.timestampPeriod) : 1.0;
        disjoint.Frequency = u64(1e9 / period);
        disjoint.Disjoint = FALSE;
        std::memcpy(data, &disjoint, sizeof(disjoint));
        break;
    }
    case gvk::QUERY_EVENT:
    {
        const BOOL done = TRUE;
        std::memcpy(data, &done, sizeof(done));
        break;
    }
    default: std::memset(data, 0, size); break;
    }
    return gvk::Result::Ok;
}

// ================================================================================================
// Command lists, ClearState, Flush
// ================================================================================================

void Context::ExecuteCommandList(gvk::CommandList* list, BOOL restoreState)
{
    if (!list)
        return;
    if (m_deferred)
    {
        Once("ExecuteCommandList on a deferred context ignored");
        return;
    }
    try
    {
        auto* cl = static_cast<CommandList*>(list);
        // The versions the list made are this context's from here on; the ones it replaced were read by its
        // commands last, which run in this frame.
        for (const CommandList::Rename& e : cl->renames)
        {
            SetVersion(e.resource, e.alloc, e.heap);
            ReleaseResource(e.resource);
        }
        cl->renames.clear();
        if (!cl->retired.empty())
        {
            retiring.insert(retiring.end(), cl->retired.begin(), cl->retired.end());
            cl->retired.clear();
            if (!m_device->stream)
                FlushRetired();
        }
        if (cl->buffers.empty())
            Once("~ a command list was executed twice; the repeat is skipped");
        else if (Cmd())
        {
            EndRendering();
            FlushPassLoads();
            // The list's entry requirements: one barrier batch at the end of the immediate buffer.
            for (const CommandList::Requirement& req : cl->requirements)
            {
                Resource* r = req.resource;
                if (r->IsBuffer())
                    RequireBuffer(r, req.stages, req.access);
                else if (req.subresource == ~0u)
                    RequireImageAll(r, req.layout, req.stages, req.access);
                else
                    RequireImage(r, RangeOfSub(r, req.subresource), req.layout, req.stages, req.access);
            }
            FlushBarriers();
            {
                std::lock_guard lock(m_queuedLock);
                if (const VkCommandBuffer own = CloseOwn())
                    m_queued.push_back({own, this});
                for (VkCommandBuffer b : cl->buffers)
                {
                    m_queued.push_back({b, cl->recordedBy});
                    if (cl->recordedBy)
                        cl->recordedBy->AddRef();
                }
            }
            cl->buffers.clear();
            // What its renderings counted is part of the query it runs in.
            for (Query* q : activeQueries)
            {
                if (q->m_desc.Query != gvk::QUERY_PIPELINE_STATISTICS)
                    continue;
                q->parts.insert(q->parts.end(), cl->statistics.begin(), cl->statistics.end());
                cl->statistics.clear();
                break;
            }
            // What the list left behind is what the immediate context tracks from now on.
            for (const CommandList::Requirement& req : cl->requirements)
            {
                Resource* r = req.resource;
                if (!req.written || (r->heap && !r->held))
                    continue;
                if (r->IsBuffer())
                    r->bufferState = req.last;
                else if (req.subresource == ~0u)
                {
                    r->states.assign(1, req.last);
                    r->uniform = true;
                }
                else
                {
                    const u32 count = SubCountOf(r);
                    if (r->uniform)
                    {
                        const ImageState s = r->states.empty() ? ImageState{} : r->states[0];
                        r->states.assign(count, s);
                        r->uniform = false;
                    }
                    if (req.subresource < r->states.size())
                        r->states[req.subresource] = req.last;
                }
            }
            for (Resource* r : cl->writtenBuffers)
                r->gpuWritten = true;
            for (Resource* r : cl->pendingReadback)
                r->gpuWritePending = true;
            pendingReadback.insert(pendingReadback.end(), cl->pendingReadback.begin(), cl->pendingReadback.end());
            cl->pendingReadback.clear();
            applied.hazardsDirty = true;
        }
    }
    catch (const std::bad_alloc&)
    {
        Once("out of memory in ExecuteCommandList");
    }
    if (!restoreState)
        ClearState();
}

gvk::Result Context::FinishCommandList(BOOL restoreState, gvk::CommandList** out)
{
    if (!out)
        return gvk::Result::InvalidArgument;
    *out = nullptr;
    if (!m_deferred)
        return gvk::Result::InvalidCall;
    try
    {
        if (!Cmd())
            return m_device->lost ? gvk::Result::DeviceLost : gvk::Result::OutOfMemory;
        // A pass does not span command lists, and a clear no rendering took belongs to this one: kept, it would run at
        // the start of whatever this context records next.
        FlushPassLoads();
        EndPass();
        auto* cl = new CommandList(m_device);
        const VkCommandBuffer cmd = CloseOwn();
        if (!cmd)
        {
            cl->Release();
            if (!restoreState)
                ClearState();
            return m_device->lost ? gvk::Result::DeviceLost : gvk::Result::Failed;
        }
        cl->buffers.push_back(cmd);
        tracker.Harvest(cl->requirements);
        cl->pendingReadback.swap(pendingReadback);
        cl->writtenBuffers.swap(writtenBuffers);
        HarvestVersions(cl->renames, cl->retired);
        cl->statistics.swap(listStatistics);
        cl->holdsFrame = std::exchange(holdsFrame, false);
        cl->recordedBy = this;
        AddRef();
        if (!restoreState)
            ClearState();
        *out = cl;
        return gvk::Result::Ok;
    }
    catch (const std::bad_alloc&)
    {
        return gvk::Result::OutOfMemory;
    }
}

void Context::ClearState()
{
    // The open pass ends with its bindings: a clear it said is still carried out.
    FlushPassLoads();
    ReleaseBindings();
    // The open command buffer keeps what it has bound; the next draw applies everything again.
    const bool rendering = m_rendering;
    const RenderingKey key = m_renderingKey;
    InvalidateApplied();
    m_rendering = rendering;
    m_renderingKey = key;
    m_targetsDirty = true;
}

void Context::Flush()
{
    if (!m_deferred)
        Submit();
}
} // namespace gvk::impl
