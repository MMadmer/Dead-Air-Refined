// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Context, part 1: the Direct3D 11 binding API with Direct3D 11's hazard rules, and the preparation of draws and
// dispatches - requirements batched into one barrier call, rendering begun lazily, the pipeline looked up
// only when pipeline state changed, every dynamic state applied by group, per-stage descriptor sets with
// dynamic constant buffer offsets (constants written again cost an offset, not a descriptor write) and
// identical sets reused from frame to frame.
#include "vk_layer.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <tuple>
#include <utility>

namespace gvk::impl
{
namespace
{
template <class... Args>
void Once(const char* fmt, Args... args)
{
    LogOnce(fmt, fmt, args...);
}

bool ClampRange(u32& start, u32& num, u32 limit, const char* what)
{
    if (u64(start) + num <= limit)
        return num != 0;
    LogOnce(what, "%s slots %u..%llu are beyond the layer limit %u; clamped", what, start, u64(start) + num - 1, limit);
    if (start >= limit)
        return false;
    num = limit - start;
    return true;
}

template <class T>
bool Assign(T*& slot, T* value)
{
    if (slot == value)
        return false;
    if (value)
        value->AddRef();
    T* old = slot;
    slot = value;
    if (old)
        old->Release();
    return true;
}

inline View* AsView(gvk::ShaderResourceView* v) { return static_cast<ShaderResourceView*>(v); }
inline View* AsView(gvk::RenderTargetView* v) { return static_cast<RenderTargetView*>(v); }
inline View* AsView(gvk::DepthStencilView* v) { return static_cast<DepthStencilView*>(v); }
inline View* AsView(gvk::UnorderedAccessView* v) { return static_cast<UnorderedAccessView*>(v); }
inline Resource* AsResource(gvk::Buffer* b) { return static_cast<Buffer*>(b); }

inline bool Overlaps(const SubRange& a, const SubRange& b)
{
    return a.firstMip < b.firstMip + b.mipCount && b.firstMip < a.firstMip + a.mipCount &&
        a.firstLayer < b.firstLayer + b.layerCount && b.firstLayer < a.firstLayer + a.layerCount;
}

inline bool Aliases(const View* a, const View* b)
{
    return a->resource == b->resource && Overlaps(a->range, b->range);
}

// What a draw or a dispatch could write as well as read.
bool CanBeOutput(const Resource* r)
{
    return (r->bindFlags & (gvk::BIND_RENDER_TARGET | gvk::BIND_DEPTH_STENCIL | gvk::BIND_UNORDERED_ACCESS)) != 0;
}

// A DSV writes unless both its planes are read-only (or the format has only the read-only one).
bool DsvWrites(const View* v)
{
    const bool depthRO = (v->dsvFlags & gvk::DSV_READ_ONLY_DEPTH) != 0;
    const bool stencilRO = (v->dsvFlags & gvk::DSV_READ_ONLY_STENCIL) != 0 || !(v->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    return !(depthRO && stencilRO);
}

// The layout of a depth-stencil attachment by its read-only planes (storage-capable images: GENERAL).
VkImageLayout DepthLayout(const View* v)
{
    if (v->resource->bindFlags & gvk::BIND_UNORDERED_ACCESS)
        return VK_IMAGE_LAYOUT_GENERAL;
    const bool stencil = (v->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
    const bool depthRO = (v->dsvFlags & gvk::DSV_READ_ONLY_DEPTH) != 0;
    const bool stencilRO = (v->dsvFlags & gvk::DSV_READ_ONLY_STENCIL) != 0 || !stencil;
    if (depthRO && stencilRO)
        return VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    if (depthRO)
        return VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL;
    if (stencilRO && stencil)
        return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL;
    return VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
}

VkPipelineStageFlags2 StageMask(Stage stage)
{
    switch (stage)
    {
    case Stage::VS: return VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    case Stage::HS: return VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT;
    case Stage::DS: return VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT;
    case Stage::GS: return VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT;
    case Stage::PS: return VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    default: return VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    }
}

VkPrimitiveTopology VkTopology(gvk::PrimitiveTopology t, u32& patchPoints)
{
    patchPoints = 0;
    switch (t)
    {
    case gvk::PRIMITIVE_TOPOLOGY_POINTLIST: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case gvk::PRIMITIVE_TOPOLOGY_LINELIST: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case gvk::PRIMITIVE_TOPOLOGY_LINESTRIP: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case gvk::PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case gvk::PRIMITIVE_TOPOLOGY_LINELIST_ADJ: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
    case gvk::PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
    case gvk::PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    case gvk::PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
    default:
        if (t >= gvk::PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST && t <= gvk::PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST)
        {
            patchPoints = u32(t) - u32(gvk::PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST) + 1;
            return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
        }
        return VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    }
}

bool IsStrip(VkPrimitiveTopology t)
{
    return t == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP || t == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP ||
        t == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY || t == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
}

VkPrimitiveTopology TopologyClass(VkPrimitiveTopology t)
{
    switch (t)
    {
    case VK_PRIMITIVE_TOPOLOGY_POINT_LIST: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST:
    case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP:
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY:
    case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case VK_PRIMITIVE_TOPOLOGY_PATCH_LIST: return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
}

// Direct3D 11 defaults of the null state objects.
const RasterizerState* DefaultRaster()
{
    static RasterizerState* state = [] {
        auto* s = static_cast<RasterizerState*>(::operator new(sizeof(RasterizerState)));
        std::memset(static_cast<void*>(s), 0, sizeof(RasterizerState));
        s->polygon = VK_POLYGON_MODE_FILL;
        s->cull = VK_CULL_MODE_BACK_BIT;
        s->front = VK_FRONT_FACE_CLOCKWISE;
        return s;
    }();
    return state;
}

struct DepthDefaults
{
    bool depthTest = true, depthWrite = true, stencilTest = false;
    VkCompareOp compare = VK_COMPARE_OP_LESS;
    VkStencilOpState face{VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS, 0xFF, 0xFF, 0};
};

// A stage whose shader stays keeps its set.
void SetStage(Context& c, Stage stage, Shader* shader)
{
    StageBindings& sb = c.stages[u32(stage)];
    if (sb.shader == shader)
        return;
    sb.shader = shader;
    sb.dirty = true;
    sb.offsetsDirty = true;
    c.applied.readsDirty = true;
    c.applied.sharedDirty |= shader && shader->iface.sharedBlocks;
    if (stage == Stage::VS)
        c.applied.vertexInputDirty = true;
}

// The first `num` of a stage's slots, each AddRef'd.
template <class T>
void GetRange(T* const* src, u32 num, T** out)
{
    for (u32 i = 0; i < num; ++i)
    {
        if (src[i])
            src[i]->AddRef();
        out[i] = src[i];
    }
}

// ---- descriptor sets ------------------------------------------------------------------------------

struct SetWriter
{
    DescriptorData data[kMaxSetItems];
    u32 count = 0;
    u32 offsets[kMaxCBs]{};
    u32 offsetCount = 0;
};

VkImageLayout SrvLayout(const Context& c, Stage stage, const Resource* r)
{
    // A depth texture a draw samples while it is its read-only depth target stays in that target's layout.
    if (stage != Stage::CS && c.dsv && (r->aspect & VK_IMAGE_ASPECT_DEPTH_BIT))
    {
        View* d = AsView(c.dsv);
        if (d->resource == r)
            return DepthLayout(d);
    }
    return Context::ReadLayout(r);
}

// The descriptor of a range of constants; a slot without one reads zeros.
VkDescriptorBufferInfo ConstantRange(const Device* dev, const gvk::Constants& bound, VkDeviceSize offset)
{
    if (!bound.buffer)
        return {dev->nulls.buffer, 0, 64 * 1024};
    return {std::bit_cast<VkBuffer>(bound.buffer), offset, (std::min)(bound.bytes, dev->limits.maxUniformBufferRange)};
}

// Fills the descriptors of the stage's shader from its bindings.
void FillSet(Context& c, Stage stage, SetWriter& w)
{
    const StageBindings& sb = c.stages[u32(stage)];
    const SetLayout* layout = sb.shader->setLayout;
    const auto output = [&](u32 slot) { return stage == Stage::CS && c.csUavs[slot] ? AsView(c.csUavs[slot]) : nullptr; };
    Device* dev = c.device();
    const bool ahead = c.Ahead();
    const NullResources& nulls = dev->nulls;
    const bool nullOk = dev->nullDescriptor;
    w.count = 0;
    w.offsetCount = 0;
    for (const SetBinding& b : layout->bindings)
    {
        const VkDescriptorType type = VkTypeOf(b.type);
        for (u32 e = 0; e < b.count; ++e)
        {
            DescriptorData& d = w.data[w.count++];
            std::memset(&d, 0, sizeof(d));
            const u32 slot = b.slot + e;
            switch (type)
            {
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
            {
                const bool dynamic = type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                const gvk::Constants bound = b.cls == kClassCB ? sb.cb[slot] : gvk::Constants{};
                d.buffer = ConstantRange(dev, bound, dynamic ? 0 : bound.offset);
                if (dynamic)
                    w.offsets[w.offsetCount++] = bound.offset;
                break;
            }
            case VK_DESCRIPTOR_TYPE_SAMPLER:
            {
                SamplerState* s = b.cls == kClassSampler && sb.samplers[slot] ? static_cast<SamplerState*>(sb.samplers[slot]) : nullptr;
                d.image.sampler = s ? s->sampler : nulls.sampler;
                break;
            }
            case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            {
                const bool storage = type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                View* v = nullptr;
                if (!storage && b.cls == kClassSRV)
                    v = c.InputView(stage, slot);
                else if (storage && b.cls == kClassUAV)
                    v = output(slot);
                VkImageView view = VK_NULL_HANDLE;
                if (v && v->resource->IsImage())
                {
                    view = v->ImageViewFor(VkImageViewType(b.viewType));
                    if (!view)
                        Once("~ a view does not match the dimension its shader declares; it reads as null");
                }
                if (view)
                {
                    Resource* r = v->resource;
                    d.image.imageView = view;
                    d.image.imageLayout = storage ? VK_IMAGE_LAYOUT_GENERAL : SrvLayout(c, stage, r);
                }
                else
                {
                    d.image.imageView = nullOk ? VK_NULL_HANDLE : nulls.ImageFor(VkImageViewType(b.viewType), storage);
                    d.image.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                }
                break;
            }
            case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
            case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            {
                const bool storage = type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
                View* v = nullptr;
                if (!storage && b.cls == kClassSRV)
                    v = c.InputView(stage, slot);
                else if (storage && b.cls == kClassUAV)
                    v = output(slot);
                if (v && v->texelView)
                    d.texel = v->texelView;
                else
                    d.texel = nullOk ? VK_NULL_HANDLE : (storage ? nulls.storageTexel : nulls.texel);
                break;
            }
            case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            {
                View* v = nullptr;
                if (b.cls == kClassSRV)
                    v = c.InputView(stage, slot);
                else if (b.cls == kClassUAV)
                    v = output(slot);
                if (v && v->resource->IsBuffer())
                {
                    Resource* r = v->resource;
                    d.buffer = {r->BufferHandle(ahead), r->BufferBase(ahead) + v->bufferOffset, v->bufferRange};
                }
                else
                    d.buffer = {nullOk ? VK_NULL_HANDLE : nulls.buffer, 0, nullOk ? VK_WHOLE_SIZE : 64 * 1024};
                break;
            }
            case VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR:
            {
                View* v = b.cls == kClassSRV && sb.srv[slot] ? AsView(sb.srv[slot]) : nullptr;
                d.accel = v ? v->accel : VK_NULL_HANDLE;
                break;
            }
            default:
                break;
            }
        }
    }
}

// The set of a stage: reused when this or an earlier frame wrote one with the same contents (a level's draws bind
// the same sets frame after frame).
VkDescriptorSet WriteSet(Context& c, const SetLayout* layout, SetWriter& w)
{
    Device* dev = c.device();
    if (!layout->update)
        return dev->emptySet;
    const u64 frame = dev->frame.load(std::memory_order_acquire);
    const u64 key = ContentsKey(w.data, w.count * sizeof(DescriptorData), layout->hash);
    VkDescriptorSet set = VK_NULL_HANDLE;
    try
    {
        bool write = false;
        set = c.writtenSets.Find(key, layout, w.data, w.count, frame, write);
        if (set && !write)
            return set;
        if (!set && (set = c.descriptors.Allocate(layout)) != VK_NULL_HANDLE)
            c.writtenSets.Add(set, key, layout, w.data, w.count, frame);
    }
    catch (...)
    {
        // Not kept: the next draw with these bindings writes another.
    }
    if (!set)
        return VK_NULL_HANDLE;
    g_vk.vkUpdateDescriptorSetWithTemplate(dev->vk, set, layout->update, w.data);
    c.Stat(Device::StatSets);
    return set;
}

// The set of a stage stays and its constants moved inside their buffers. Answers whether an offset is another one.
bool TakeOffsets(StageBindings& sb)
{
    u32 n = 0;
    bool moved = false;
    for (const SetBinding& b : sb.shader->setLayout->bindings)
    {
        if (VkTypeOf(b.type) != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
            continue;
        for (u32 e = 0; e < b.count; ++e, ++n)
        {
            const u32 offset = b.cls == kClassCB ? sb.cb[b.slot + e].offset : 0;
            moved |= offset != sb.dynamicOffsets[n];
            sb.dynamicOffsets[n] = offset;
        }
    }
    sb.offsetsDirty = false;
    return moved;
}
} // namespace

// The set all the stages share. Every graphics layout begins with it, so it stays bound from pipeline to pipeline.
bool Context::BindShared(const PipelineLayout* layout)
{
    gvk::Constants wanted[kSharedBlockCount];
    std::copy(std::begin(applied.shared), std::end(applied.shared), std::begin(wanted));
    bool read = false;
    for (u32 i = 0; i < kGraphicsStages; ++i)
    {
        const StageBindings& sb = stages[i];
        for (u32 m = sb.shader ? sb.shader->iface.sharedBlocks : 0; m; m &= m - 1)
        {
            const u32 block = u32(std::countr_zero(m));
            wanted[block] = sb.cb[sb.shader->iface.sharedSlots[block]];
            read = true;
        }
    }
    if (!read || (applied.sharedBound && std::equal(std::begin(wanted), std::end(wanted), std::begin(applied.shared))))
    {
        applied.sharedDirty = false;
        return true;
    }

    SetWriter w;
    bool another = !applied.sharedBound;
    for (u32 i = 0; i < kSharedBlockCount; ++i)
    {
        DescriptorData& d = w.data[w.count++];
        std::memset(&d, 0, sizeof(d));
        d.buffer = ConstantRange(m_device, wanted[i], 0);
        w.offsets[w.offsetCount++] = wanted[i].offset;
        another |= wanted[i].buffer != applied.shared[i].buffer || wanted[i].bytes != applied.shared[i].bytes;
    }
    if (another)
    {
        const VkDescriptorSet set = WriteSet(*this, m_device->layouts.Shared(), w);
        if (!set)
            return false;
        applied.sharedSet = set;
    }
    else
        Stat(Device::StatOffsetsOnly);
    g_vk.vkCmdBindDescriptorSets(m_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout->layout, kSharedSet, 1, &applied.sharedSet,
        w.offsetCount, w.offsets);
    std::copy(std::begin(wanted), std::end(wanted), std::begin(applied.shared));
    applied.sharedBound = true;
    applied.sharedDirty = false;
    return true;
}

VkPipeline Context::GraphicsPipeline(const GraphicsPipelineDesc& d)
{
    const u64 hash = d.Hash();
    // An optimized pipeline that replaced a fast-linked one shows as a new generation.
    const u64 generation = m_device->pipelines.Generation();
    PipelineSlot& slot = pipelineSlots[(hash ^ (hash >> 29)) & 255];
    if (slot.pipeline && slot.hash == hash && slot.generation == generation)
        return slot.pipeline;
    const VkPipeline pipeline = m_device->pipelines.Graphics(d, hash);
    if (pipeline)
        slot = {hash, generation, pipeline};
    return pipeline;
}

// ================================================================================================
// Layout policy
// ================================================================================================

VkImageLayout Context::ReadLayout(const Resource* r)
{
    return (r->bindFlags & gvk::BIND_UNORDERED_ACCESS) ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
}

VkImageLayout Context::TransferLayout(const Resource* r, bool dst)
{
    if (r->bindFlags & gvk::BIND_UNORDERED_ACCESS)
        return VK_IMAGE_LAYOUT_GENERAL;
    return dst ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
}

// ================================================================================================
// Hazards
// ================================================================================================

View* Context::InputView(Stage stage, u32 slot) const
{
    const StageBindings& sb = stages[u32(stage)];
    if (!sb.srv[slot])
        return nullptr;
    View* v = AsView(sb.srv[slot]);
    if (!(sb.srvOutputs >> slot & 1u))
        return v;
    return Homeless(v->resource) || Writes(stage, v) ? nullptr : v;
}

bool Context::Homeless(Resource* r) const
{
    // (Who holds the memory at a list's place in the frame is known when the list is executed.)
    if (m_deferred || !r->heap || r->held)
        return false;
    if (!r->told && ReadTooLate(r))
    {
        r->told = true;
        Log("! [vulkan] '%s' is read after another target took the memory they share: it reads as zeros", r->censusName);
    }
    return true;
}

void Context::TellUnplanned(Resource* r) const
{
    r->told = true;
    Log("! [vulkan] '%s' is used in the pass '%s', which its place in memory was not planned for", r->censusName,
        framePassName ? framePassName : "between two frames");
}

// One that held its memory earlier in this frame is read after it lost it. A pass that did not run leaves its target bound
// where it is read, which is no fault: who reads asks first whether the pass ran.
bool Context::ReadTooLate(const Resource* r) const
{
    return r->heldSince == m_device->frame.load(std::memory_order_relaxed);
}

void Context::TakeMemory(Resource* r, VkPipelineStageFlags2 wanted, VkAccessFlags2 access)
{
    if (!IsWriteAccess(access) && !r->told && ReadTooLate(r))
    {
        r->told = true;
        Log("! [vulkan] '%s' is read while it does not hold the memory it shares: its contents are undefined",
            r->censusName);
    }
    r->heap->Take(*r);
    r->heldSince = m_device->frame.load(std::memory_order_relaxed);
    // The image's own barrier covers what was written through it alone, and a driver may leave out the caches that an image
    // of its usage is never written through: what the earlier holders wrote would land on the new contents later.
    if (const ImageState& earlier = r->states[0]; earlier.writeAccess)
    {
        memoryBarrier.srcStageMask |= earlier.writeStages;
        memoryBarrier.srcAccessMask |= earlier.writeAccess;
        memoryBarrier.dstStageMask |= wanted;
        memoryBarrier.dstAccessMask |= access;
        memoryBarrierPending = true;
    }
    for (StageBindings& sb : stages)
    {
        for (u32 m = sb.shader ? sb.srvOutputs & sb.shader->iface.srvMask : 0; m; m &= m - 1)
        {
            if (AsView(sb.srv[std::countr_zero(m)])->resource->heap)
            {
                sb.dirty = true;
                break;
            }
        }
    }
    applied.hazardsDirty = true;
}

bool Context::Writes(Stage stage, const View* view) const
{
    if (stage == Stage::CS)
    {
        const Shader* cs = stages[u32(Stage::CS)].shader;
        for (u32 m = cs ? cs->iface.uavMask : 0; m; m &= m - 1)
        {
            gvk::UnorderedAccessView* uav = csUavs[std::countr_zero(m)];
            if (uav && Aliases(AsView(uav), view))
                return true;
        }
        return false;
    }
    for (gvk::RenderTargetView* rtv : rtvs)
    {
        if (rtv && Aliases(AsView(rtv), view))
            return true;
    }
    return dsv && DsvWrites(AsView(dsv)) && Aliases(AsView(dsv), view);
}

void Context::TargetChanged(const View* target)
{
    for (StageBindings& sb : stages)
    {
        if (!sb.shader || &sb == &stages[u32(Stage::CS)])
            continue;
        for (u32 m = sb.srvOutputs & sb.shader->iface.srvMask; m; m &= m - 1)
        {
            if (AsView(sb.srv[std::countr_zero(m)])->resource == target->resource)
            {
                sb.dirty = true;
                break;
            }
        }
    }
}

void Context::ReleaseBindings()
{
    for (StageBindings& sb : stages)
        sb = StageBindings{};
    program = nullptr;
    Assign(computeShader, static_cast<gvk::ComputeShader*>(nullptr));
    inputLayout = nullptr;
    for (VertexBufferBinding& vb : vbs)
        vb = VertexBufferBinding{};
    boundVBs = movingVBs = 0;
    indexBuffer = nullptr;
    indexFormat = gvk::FORMAT_R16_UINT;
    indexOffset = 0;
    topology = gvk::PRIMITIVE_TOPOLOGY_UNDEFINED;
    blendState = nullptr;
    blendFactor[0] = blendFactor[1] = blendFactor[2] = blendFactor[3] = 1.f;
    sampleMask = 0xffffffff;
    depthState = nullptr;
    stencilRef = 0;
    rasterState = nullptr;
    numViewports = numScissors = 0;
    for (gvk::RenderTargetView*& r : rtvs)
        Assign(r, static_cast<gvk::RenderTargetView*>(nullptr));
    numRTVs = 0;
    Assign(dsv, static_cast<gvk::DepthStencilView*>(nullptr));
    for (gvk::UnorderedAccessView*& u : csUavs)
        Assign(u, static_cast<gvk::UnorderedAccessView*>(nullptr));
    shadingRate = 0;
    shadingRateImage = false;
    rateCombiner = 0;
    Assign(rateImage, static_cast<gvk::Resource*>(nullptr));
    Assign(begunRate.image, static_cast<gvk::Resource*>(nullptr));
    begunRate = gvk::PassRate{};
    pass = PassOps{};
    m_targetsDirty = true;
    RenewHolds();
}

void Context::RenewHolds()
{
    m_letGo.swap(held);
    ++m_holding;
    const auto keep = [this](auto* object) {
        if (object)
            Hold(object);
    };
    for (const StageBindings& sb : stages)
    {
        for (gvk::ShaderResourceView* view : sb.srv)
            keep(view);
        for (gvk::SamplerState* sampler : sb.samplers)
            keep(sampler);
    }
    for (const VertexBufferBinding& vb : vbs)
        keep(vb.buffer);
    keep(indexBuffer);
    keep(program);
    keep(inputLayout);
    keep(blendState);
    keep(depthState);
    keep(rasterState);
    for (gvk::Object* object : m_letGo)
        object->Release();
    m_letGo.clear();
}

// ================================================================================================
// Draw and dispatch preparation
// ================================================================================================

bool Context::PrepareDraw(bool indexed)
{
    if (m_device->lost)
        return false;
    const bool ahead = Ahead();
    ++workSinceSubmit;
    StageBindings& vsb = stages[u32(Stage::VS)];
    Shader* vs = vsb.shader;
    if (!vs)
    {
        Once("~ a draw without a vertex shader was skipped");
        return false;
    }
    if (!numViewports)
    {
        Once("~ a draw without a viewport was skipped (it rasterizes nothing)");
        return false;
    }
    if (!Cmd())
        return false;
    Device* dev = m_device;

    // ---- targets: a change ends the rendering ----
    // Only the rate image going away keeps it: the image stays attached and the combiner ignores it
    // (a lamp's stencil mask and its light pass alternate so, twice a lamp).
    if (m_targetsDirty)
    {
        const RenderingKey key = CurrentTargets();
        if (m_rendering && !(key == m_renderingKey))
        {
            RenderingKey kept = key;
            kept.rate = m_renderingKey.rate;
            if (key.rate || !(kept == m_renderingKey))
                EndRendering();
        }
        m_targetsDirty = false;
    }

    // ---- a rendering of the pass's attachments that goes on clears them in place ----
    if (keptCount)
        FlushKeptClears();
    if (m_rendering && pass.LoadsPending())
        FlushPassLoads();

    // ---- requirements of everything the draw reads and writes ----
    const bool everything = applied.hazardsDirty || !m_rendering;
    if (everything || applied.readsDirty)
    {
        // Attachments only when a rendering begins: draws inside one keep rasterization order.
        if (!m_rendering)
        {
            for (u32 i = 0; i < numRTVs; ++i)
            {
                if (!rtvs[i])
                    continue;
                View* v = AsView(rtvs[i]);
                Resource* r = v->resource;
                const VkImageLayout layout = (r->bindFlags & gvk::BIND_UNORDERED_ACCESS) ? VK_IMAGE_LAYOUT_GENERAL :
                                                                                             VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
                RequireImage(r, v->range, layout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            }
            if (dsv)
            {
                View* v = AsView(dsv);
                VkAccessFlags2 access = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
                if (DsvWrites(v))
                    access |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                RequireImage(v->resource, v->range, DepthLayout(v),
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, access);
            }
            if (shadingRateImage && rateImage && dev->caps.shadingRate)
            {
                Resource* r = Resource::From(rateImage);
                if (r && r->IsImage() && (r->imageInfo.usage & VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR))
                    RequireImageAll(r, VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR,
                        VK_ACCESS_2_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT_KHR);
            }
        }
        const Stage graphics[5] = {Stage::VS, Stage::HS, Stage::DS, Stage::GS, Stage::PS};
        for (Stage s : graphics)
        {
            StageBindings& sb = stages[u32(s)];
            if (everything)
                sb.met = 0;
            if (!sb.shader)
                continue;
            const VkPipelineStageFlags2 mask = StageMask(s);
            for (u32 m = sb.shader->iface.srvMask & ~sb.met; m; m &= m - 1)
            {
                const u32 slot = u32(std::countr_zero(m));
                View* v = InputView(s, slot);
                if (!v)
                    continue;
                sb.met |= 1u << slot;
                Resource* r = v->resource;
                if (r->IsBuffer())
                {
                    if (r->gpuWritten)
                        RequireBuffer(r, mask, VK_ACCESS_2_SHADER_READ_BIT);
                }
                else
                    RequireImage(r, v->range, SrvLayout(*this, s, r), mask, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
        }
        for (u32 m = boundVBs; m; m &= m - 1)
        {
            Resource* r = AsResource(vbs[std::countr_zero(m)].buffer);
            if (r->gpuWritten)
                RequireBuffer(r, VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT);
        }
        if (indexed && indexBuffer && AsResource(indexBuffer)->gpuWritten)
            RequireBuffer(AsResource(indexBuffer), VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT);
        applied.hazardsDirty = false;
        applied.readsDirty = false;
    }
    if (BarriersPending())
    {
        // Barriers cannot go inside a rendering: it ends and begins again (LOAD keeps the contents).
        if (m_rendering)
            EndRendering();
        FlushBarriers();
    }
    if (!m_rendering && !BeginRendering())
        return false;

    // ---- pipeline ----
    u32 patchPoints = 0;
    const VkPrimitiveTopology vkTopology = VkTopology(topology, patchPoints);
    if (vkTopology == VK_PRIMITIVE_TOPOLOGY_MAX_ENUM)
    {
        Once("~ a draw without a primitive topology was skipped");
        return false;
    }
    if (TopologyClass(vkTopology) != TopologyClass(applied.vkTopology) && !dev->topologyUnrestricted)
        applied.pipelineDirty = true;
    if (patchPoints != applied.patchPoints && !dev->patchControlPointsDynamic)
        applied.pipelineDirty = true;
    if (applied.pipelineDirty || applied.pipelineGeneration != dev->pipelines.Generation())
    {
        GraphicsPipelineDesc d;
        static_cast<GraphicsStages&>(d) = static_cast<Program*>(program)->Stages();
        if (!dev->vertexInputDynamic)
            d.inputLayout = inputLayout ? static_cast<InputLayout*>(inputLayout) : nullptr;
        if (!dev->eds3Blend)
            d.blend = blendState ? static_cast<BlendState*>(blendState) : nullptr;
        if (!(dev->eds3Polygon && dev->eds3DepthClamp))
            d.raster = rasterState ? static_cast<RasterizerState*>(rasterState) : nullptr;
        d.sampleMask = dev->eds3SampleMask ? 0xffffffff : sampleMask;
        d.alphaToCoverage = !dev->eds3AlphaToCoverage && blendState && static_cast<BlendState*>(blendState)->alphaToCoverage;
        d.topologyClass = dev->topologyUnrestricted ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : TopologyClass(vkTopology);
        d.patchPoints = dev->patchControlPointsDynamic ? (vkTopology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST ? 3 : 0) : patchPoints;
        if (d.hs && !dev->patchControlPointsDynamic)
            d.patchPoints = patchPoints;
        d.numRTVs = numRTVs;
        for (u32 i = 0; i < numRTVs; ++i)
        {
            if (rtvs[i])
            {
                View* v = AsView(rtvs[i]);
                d.rtvFormats[i] = v->viewInfo.format ? v->viewInfo.format : v->resource->imageInfo.format;
            }
            else
                d.rtvFormats[i] = VK_FORMAT_UNDEFINED;
        }
        if (dsv)
        {
            View* v = AsView(dsv);
            Resource* r = v->resource;
            if (r->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)
                d.depthFormat = r->imageInfo.format;
            if (r->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)
                d.stencilFormat = r->imageInfo.format;
        }
        d.shadingRate = m_renderingKey.rate != VK_NULL_HANDLE;
        // The bound pipeline's own description (a rate image, the targets or a state object came back the same):
        // nothing to look up.
        const u64 content = d.Content();
        if (applied.pipeline && applied.layout && d == applied.desc && content == applied.descContent &&
            applied.pipelineGeneration == dev->pipelines.Generation())
            applied.pipelineDirty = false;
        else
        {
            const VkPipeline pipeline = GraphicsPipeline(d);
            if (!pipeline)
                return false;
            if (pipeline != applied.pipeline)
            {
                g_vk.vkCmdBindPipeline(m_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                Stat(Device::StatPipelineBinds);
                applied.pipeline = pipeline;
            }
            if (d.layout != applied.layout)
            {
                applied.layout = d.layout;
                applied.setsBound = false;
                applied.bindlessBound = false;
            }
            applied.desc = d;
            applied.descContent = content;
            applied.pipelineGeneration = dev->pipelines.Generation();
            applied.pipelineDirty = false;
        }
    }

    // ---- dynamic state ----
    const RasterizerState* rs = rasterState ? static_cast<RasterizerState*>(rasterState) : DefaultRaster();
    if (applied.viewportDirty)
    {
        VkViewport vps[kMaxViewports];
        VkRect2D rects[kMaxViewports];
        const u32 n = numViewports;
        for (u32 i = 0; i < n; ++i)
        {
            const gvk::Viewport& v = viewports[i];
            // Negative height: D3D's y-down viewport with D3D's clip space (no shader flip).
            float w = v.Width, h = v.Height;
            bool empty = w <= 0.f || h <= 0.f;
            if (empty)
                w = h = 1.f;
            vps[i] = {v.TopLeftX, v.TopLeftY + h, w, -h, std::clamp(v.MinDepth, 0.f, 1.f), std::clamp(v.MaxDepth, 0.f, 1.f)};
            if (rs->scissor)
            {
                const gvk::Rect r = i < numScissors ? scissors[i] : gvk::Rect{0, 0, 0, 0};
                const s32 left = (std::max)(s32(0), r.left), top = (std::max)(s32(0), r.top);
                rects[i] = {{left, top}, {u32((std::max)(s32(0), r.right - left)), u32((std::max)(s32(0), r.bottom - top))}};
            }
            else
                rects[i] = {{0, 0}, {32767u, 32767u}};
            if (empty)
                rects[i] = {{0, 0}, {0, 0}};
        }
        g_vk.vkCmdSetViewportWithCount(m_cmd, n, vps);
        g_vk.vkCmdSetScissorWithCount(m_cmd, n, rects);
        applied.viewportDirty = false;
    }
    if (applied.rasterDirty)
    {
        g_vk.vkCmdSetCullMode(m_cmd, rs->cull);
        g_vk.vkCmdSetFrontFace(m_cmd, rs->front);
        // Dynamic in every pipeline (Direct3D 11 has no rasterizer discard): off, but it must be set.
        g_vk.vkCmdSetRasterizerDiscardEnable(m_cmd, VK_FALSE);
        g_vk.vkCmdSetDepthBiasEnable(m_cmd, rs->depthBias ? VK_TRUE : VK_FALSE);
        if (rs->depthBias)
            g_vk.vkCmdSetDepthBias(m_cmd, float(rs->desc11.DepthBias), dev->depthBiasClamp ? rs->desc11.DepthBiasClamp : 0.f,
                rs->desc11.SlopeScaledDepthBias);
        if (dev->eds3Polygon)
            g_vk.vkCmdSetPolygonModeEXT(m_cmd, rs->polygon);
        if (dev->eds3DepthClamp)
            g_vk.vkCmdSetDepthClampEnableEXT(m_cmd, rs->depthClamp ? VK_TRUE : VK_FALSE);
        if (dev->eds3DepthClip)
            g_vk.vkCmdSetDepthClipEnableEXT(m_cmd, rs->depthClamp ? VK_FALSE : VK_TRUE);
        applied.rasterDirty = false;
    }
    if (applied.depthDirty)
    {
        const DepthStencilState* ds = depthState ? static_cast<DepthStencilState*>(depthState) : nullptr;
        static const DepthDefaults defaults;
        const bool hasDepth = dsv != nullptr;
        const bool test = (ds ? ds->depthTest : defaults.depthTest) && hasDepth;
        g_vk.vkCmdSetDepthTestEnable(m_cmd, test ? VK_TRUE : VK_FALSE);
        g_vk.vkCmdSetDepthWriteEnable(m_cmd, test && (ds ? ds->depthWrite : defaults.depthWrite) ? VK_TRUE : VK_FALSE);
        g_vk.vkCmdSetDepthCompareOp(m_cmd, ds ? ds->depthCompare : defaults.compare);
        g_vk.vkCmdSetDepthBoundsTestEnable(m_cmd, VK_FALSE);
        const bool stencil = ds && ds->stencilTest && hasDepth;
        g_vk.vkCmdSetStencilTestEnable(m_cmd, stencil ? VK_TRUE : VK_FALSE);
        const VkStencilOpState& front = ds ? ds->front : defaults.face;
        const VkStencilOpState& back = ds ? ds->back : defaults.face;
        g_vk.vkCmdSetStencilOp(m_cmd, VK_STENCIL_FACE_FRONT_BIT, front.failOp, front.passOp, front.depthFailOp, front.compareOp);
        g_vk.vkCmdSetStencilOp(m_cmd, VK_STENCIL_FACE_BACK_BIT, back.failOp, back.passOp, back.depthFailOp, back.compareOp);
        g_vk.vkCmdSetStencilCompareMask(m_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, front.compareMask);
        g_vk.vkCmdSetStencilWriteMask(m_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, front.writeMask);
        applied.depthDirty = false;
    }
    if (applied.stencilRefDirty)
    {
        g_vk.vkCmdSetStencilReference(m_cmd, VK_STENCIL_FACE_FRONT_AND_BACK, stencilRef & 0xFF);
        applied.stencilRefDirty = false;
    }
    if (applied.blendFactorDirty)
    {
        g_vk.vkCmdSetBlendConstants(m_cmd, blendFactor);
        applied.blendFactorDirty = false;
    }
    if (applied.blendDirty && dev->eds3Blend && numRTVs)
    {
        const BlendState* bs = blendState ? static_cast<BlendState*>(blendState) : nullptr;
        VkBool32 enables[kMaxRTVs];
        VkColorBlendEquationEXT equations[kMaxRTVs];
        VkColorComponentFlags masks[kMaxRTVs];
        for (u32 i = 0; i < numRTVs; ++i)
        {
            if (bs)
            {
                const VkPipelineColorBlendAttachmentState& a = bs->attachments[i];
                enables[i] = a.blendEnable;
                equations[i] = {a.srcColorBlendFactor, a.dstColorBlendFactor, a.colorBlendOp, a.srcAlphaBlendFactor,
                    a.dstAlphaBlendFactor, a.alphaBlendOp};
                masks[i] = a.colorWriteMask;
            }
            else
            {
                enables[i] = VK_FALSE;
                equations[i] = {VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE,
                    VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD};
                masks[i] = 0xF;
            }
        }
        g_vk.vkCmdSetColorBlendEnableEXT(m_cmd, 0, numRTVs, enables);
        g_vk.vkCmdSetColorBlendEquationEXT(m_cmd, 0, numRTVs, equations);
        g_vk.vkCmdSetColorWriteMaskEXT(m_cmd, 0, numRTVs, masks);
        applied.blendDirty = false;
    }
    if (applied.multisampleDirty)
    {
        if (dev->eds3SampleMask)
        {
            const VkSampleMask mask = sampleMask;
            g_vk.vkCmdSetSampleMaskEXT(m_cmd, VK_SAMPLE_COUNT_1_BIT, &mask);
        }
        if (dev->eds3AlphaToCoverage)
        {
            const bool a2c = blendState && static_cast<BlendState*>(blendState)->alphaToCoverage;
            g_vk.vkCmdSetAlphaToCoverageEnableEXT(m_cmd, a2c ? VK_TRUE : VK_FALSE);
        }
        applied.multisampleDirty = false;
    }
    const bool restart = indexed && IsStrip(vkTopology);
    if (applied.topologyDirty || vkTopology != applied.vkTopology || restart != applied.restart)
    {
        g_vk.vkCmdSetPrimitiveTopology(m_cmd, vkTopology);
        g_vk.vkCmdSetPrimitiveRestartEnable(m_cmd, restart ? VK_TRUE : VK_FALSE);
        applied.vkTopology = vkTopology;
        applied.restart = restart;
    }
    if (dev->patchControlPointsDynamic && vkTopology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
        (applied.topologyDirty || patchPoints != applied.patchPoints))
        g_vk.vkCmdSetPatchControlPointsEXT(m_cmd, patchPoints);
    applied.patchPoints = patchPoints;
    applied.topologyDirty = false;
    if (dev->caps.shadingRate)
    {
        // The rate values: log2(width) << 2 | log2(height), the same encoding as a rate image.
        VkExtent2D size{1u << ((shadingRate >> 2) & 3), 1u << (shadingRate & 3)};
        // A rate image that is asked for and absent from this rendering reads 1x1: OVERRIDE and MIN then give 1x1,
        // the other combiners the base rate.
        if (shadingRateImage && !m_renderingKey.rate && (rateCombiner == 1 || rateCombiner == 2))
            size = {1, 1};
        // The combiners map 1:1 (SUM of log2 rates is MUL); without non-trivial ops the image replaces.
        VkFragmentShadingRateCombinerOpKHR image = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
        if (m_renderingKey.rate && shadingRateImage)
        {
            static constexpr VkFragmentShadingRateCombinerOpKHR kOps[] = {VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR,
                VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR, VK_FRAGMENT_SHADING_RATE_COMBINER_OP_MIN_KHR,
                VK_FRAGMENT_SHADING_RATE_COMBINER_OP_MAX_KHR, VK_FRAGMENT_SHADING_RATE_COMBINER_OP_MUL_KHR};
            image = rateCombiner < std::size(kOps) ? kOps[rateCombiner] : VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR;
            if (image > VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR &&
                !dev->shadingRateProperties.fragmentShadingRateNonTrivialCombinerOps)
                image = VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR;
        }
        // Set again only when it differs: passes that end and begin with one rate leave it as it is.
        if (applied.rateDirty || size.width != applied.rateSize.width || size.height != applied.rateSize.height ||
            image != applied.rateImageOp)
        {
            const VkFragmentShadingRateCombinerOpKHR ops[2] = {VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR, image};
            g_vk.vkCmdSetFragmentShadingRateKHR(m_cmd, &size, ops);
            applied.rateSize = size;
            applied.rateImageOp = image;
            applied.rateDirty = false;
        }
    }

    // ---- vertex input ----
    if (applied.vertexInputDirty && dev->vertexInputDynamic)
    {
        InputLayout* il = inputLayout ? static_cast<InputLayout*>(inputLayout) : nullptr;
        u64 key = HashCombine(il ? il->hash : 0, vs->hash);
        for (u32 m = il ? il->slotMask : 0; m; m &= m - 1)
            key = HashCombine(key, vbs[std::countr_zero(m)].stride);
        if (key != applied.vertexInputKey)
        {
            VkVertexInputBindingDescription2EXT bindings[kMaxVBs];
            VkVertexInputAttributeDescription2EXT attributes[32];
            u32 bindingCount = 0, attributeCount = 0, used = 0;
            if (il)
            {
                for (const ShaderInterface::Var& in : vs->iface.inputs)
                {
                    for (const InputLayout::Element& e : il->elements)
                    {
                        if (e.index != in.index || e.semantic != in.semantic)
                            continue;
                        if (attributeCount < 32)
                        {
                            attributes[attributeCount++] = {VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT,
                                nullptr, in.location, e.slot, e.format, e.offset};
                            used |= 1u << e.slot;
                        }
                        break;
                    }
                }
                for (u32 slot = 0; slot < kMaxVBs; ++slot)
                {
                    if (!(used & (1u << slot)))
                        continue;
                    bindings[bindingCount++] = {VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT, nullptr, slot,
                        vbs[slot].stride, il->slotInstance[slot] ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX, 1};
                }
            }
            g_vk.vkCmdSetVertexInputEXT(m_cmd, bindingCount, bindings, attributeCount, attributes);
            applied.vertexInputKey = key;
        }
        applied.vertexInputDirty = false;
    }
    // Vertex buffers (versions of dynamic buffers move their offset).
    const auto placeOf = [&](u32 slot) {
        const Resource* r = vbs[slot].buffer ? AsResource(vbs[slot].buffer) : nullptr;
        if (const VkBuffer buffer = r ? r->BufferHandle(ahead) : VK_NULL_HANDLE)
            return std::pair{buffer, r->BufferBase(ahead) + vbs[slot].offset};
        return std::pair{dev->nullDescriptor ? VkBuffer(VK_NULL_HANDLE) : dev->nulls.buffer, VkDeviceSize(0)};
    };
    bool vbMoved = applied.vbDirty;
    for (u32 m = movingVBs; m && !vbMoved; m &= m - 1)
    {
        const u32 slot = u32(std::countr_zero(m));
        vbMoved = placeOf(slot) != std::pair{applied.vbBuffers[slot], applied.vbOffsets[slot]};
    }
    if (vbMoved && boundVBs)
    {
        const u32 count = u32(std::bit_width(boundVBs));
        VkDeviceSize strides[kMaxVBs];
        for (u32 i = 0; i < count; ++i)
        {
            std::tie(applied.vbBuffers[i], applied.vbOffsets[i]) = placeOf(i);
            strides[i] = vbs[i].stride;
        }
        g_vk.vkCmdBindVertexBuffers2(m_cmd, 0, count, applied.vbBuffers, applied.vbOffsets, nullptr,
            dev->vertexInputDynamic ? nullptr : strides);
    }
    applied.vbDirty = false;
    if (indexed)
    {
        Resource* r = indexBuffer ? AsResource(indexBuffer) : nullptr;
        if (!r)
        {
            Once("~ an indexed draw without an index buffer was skipped");
            return false;
        }
        const VkBuffer buffer = r->BufferHandle(ahead);
        const VkDeviceSize offset = r->BufferBase(ahead) + indexOffset;
        if (applied.ibDirty || buffer != applied.ibBuffer || offset != applied.ibOffset)
        {
            g_vk.vkCmdBindIndexBuffer(m_cmd, buffer, offset,
                indexFormat == gvk::FORMAT_R32_UINT ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
            applied.ibBuffer = buffer;
            applied.ibOffset = offset;
            applied.ibDirty = false;
        }
    }

    // ---- descriptor sets: the shared one, then one bind call for every stage's that changed ----
    const PipelineLayout* layout = applied.layout;
    if (applied.sharedDirty && !BindShared(layout))
        return false;
    const Stage order[kGraphicsStages] = {Stage::VS, Stage::PS, Stage::GS, Stage::HS, Stage::DS};
    u32 lo = kGraphicsStages, hi = 0;
    for (u32 i = 0; i < layout->setCount; ++i)
    {
        StageBindings& sb = stages[u32(order[i])];
        if (!sb.shader)
        {
            if (!applied.setsBound || applied.sets[i] != dev->emptySet)
            {
                applied.sets[i] = dev->emptySet;
                sb.dynamicCount = 0;
                lo = (std::min)(lo, i);
                hi = (std::max)(hi, i + 1);
            }
            continue;
        }
        if (sb.dirty || !applied.setsBound)
        {
            SetWriter w;
            FillSet(*this, order[i], w);
            const VkDescriptorSet set = WriteSet(*this, sb.shader->setLayout, w);
            if (!set)
                return false;
            sb.set = set;
            std::memcpy(sb.dynamicOffsets, w.offsets, sizeof(u32) * w.offsetCount);
            sb.dynamicCount = w.offsetCount;
            sb.dirty = false;
            sb.offsetsDirty = false;
            applied.sets[i] = set;
            lo = (std::min)(lo, i);
            hi = (std::max)(hi, i + 1);
        }
        else if (sb.offsetsDirty && TakeOffsets(sb))
        {
            Stat(Device::StatOffsetsOnly);
            lo = (std::min)(lo, i);
            hi = (std::max)(hi, i + 1);
        }
    }
    if (lo < hi)
    {
        u32 offsets[kMaxCBs * kGraphicsStages];
        u32 offsetCount = 0;
        for (u32 i = lo; i < hi; ++i)
        {
            const StageBindings& sb = stages[u32(order[i])];
            if (!sb.shader)
                continue;
            std::memcpy(offsets + offsetCount, sb.dynamicOffsets, sizeof(u32) * sb.dynamicCount);
            offsetCount += sb.dynamicCount;
        }
        g_vk.vkCmdBindDescriptorSets(m_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout->layout, kFirstStageSet + lo, hi - lo,
            applied.sets + lo, offsetCount, offsets);
        applied.setsBound = true;
    }
    if (layout->bindless && !applied.bindlessBound)
    {
        g_vk.vkCmdBindDescriptorSets(m_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout->layout, kGraphicsBindlessSet, 1,
            &dev->bindless.set, 0, nullptr);
        applied.bindlessBound = true;
    }

    Stat(Device::StatDraws);
    return true;
}

bool Context::PrepareDispatch()
{
    if (m_device->lost)
        return false;
    ++workSinceSubmit;
    StageBindings& sb = stages[u32(Stage::CS)];
    Shader* cs = sb.shader;
    if (!cs)
    {
        Once("~ a dispatch without a compute shader was skipped");
        return false;
    }
    if (!Cmd())
        return false;
    Device* dev = m_device;
    EndRendering();
    FlushPassLoads();

    for (u32 m = cs->iface.srvMask; m; m &= m - 1)
    {
        const u32 slot = u32(std::countr_zero(m));
        View* v = InputView(Stage::CS, slot);
        if (!v)
            continue;
        Resource* r = v->resource;
        if (r->IsBuffer())
        {
            if (r->gpuWritten)
                RequireBuffer(r, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
        }
        else
            RequireImage(r, v->range, ReadLayout(r), VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    for (u32 m = cs->iface.uavMask; m; m &= m - 1)
    {
        const u32 slot = u32(std::countr_zero(m));
        if (!csUavs[slot])
            continue;
        View* v = AsView(csUavs[slot]);
        Resource* r = v->resource;
        constexpr VkAccessFlags2 rw = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        if (r->IsBuffer())
            RequireBuffer(r, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, rw);
        else
            RequireImage(r, v->range, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, rw);
    }
    FlushBarriers();

    if (!cs->computeLayout)
        return false;
    const VkPipeline pipeline = dev->pipelines.Compute(cs, cs->computeLayout);
    if (!pipeline)
        return false;
    if (pipeline != applied.computePipeline)
    {
        g_vk.vkCmdBindPipeline(m_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        applied.computePipeline = pipeline;
        if (applied.computeLayout != cs->computeLayout)
        {
            applied.computeLayout = cs->computeLayout;
            applied.computeSetBound = false;
            applied.computeBindlessBound = false;
            applied.computePushDirty = true;
        }
    }
    bool bind = !applied.computeSetBound;
    if (sb.dirty || !applied.computeSetBound)
    {
        SetWriter w;
        FillSet(*this, Stage::CS, w);
        const VkDescriptorSet set = WriteSet(*this, cs->setLayout, w);
        if (!set)
            return false;
        sb.set = set;
        std::memcpy(sb.dynamicOffsets, w.offsets, sizeof(u32) * w.offsetCount);
        sb.dynamicCount = w.offsetCount;
        sb.dirty = false;
        sb.offsetsDirty = false;
        bind = true;
    }
    else if (sb.offsetsDirty)
        bind = TakeOffsets(sb);
    if (bind)
    {
        g_vk.vkCmdBindDescriptorSets(m_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cs->computeLayout->layout, 0, 1, &sb.set,
            sb.dynamicCount, sb.dynamicOffsets);
        applied.computeSet = sb.set;
        applied.computeSetBound = true;
    }
    // The RT lane: the device's bindless set and the push constants (vk_raytracing.cpp).
    if (cs->iface.bindless && !applied.computeBindlessBound && dev->bindless.set)
    {
        g_vk.vkCmdBindDescriptorSets(m_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cs->computeLayout->layout, kComputeBindlessSet, 1,
            &dev->bindless.set, 0, nullptr);
        applied.computeBindlessBound = true;
    }
    if (cs->iface.pushConstants && applied.computePushDirty)
    {
        g_vk.vkCmdPushConstants(m_cmd, cs->computeLayout->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, cs->iface.pushConstants,
            computePush);
        applied.computePushDirty = false;
    }
    Stat(Device::StatDispatches);
    return true;
}

// ================================================================================================
// Draws and dispatches
// ================================================================================================

void Context::DrawIndexed(u32 indexCount, u32 startIndex, int baseVertex)
{
    if (indexCount && PrepareDraw(true))
        g_vk.vkCmdDrawIndexed(m_cmd, indexCount, 1, startIndex, baseVertex, 0);
}

void Context::IndexedRanges(const DrawRange* ranges, u32 count)
{
    static_assert(sizeof(DrawRange) == sizeof(VkMultiDrawIndexedInfoEXT) &&
        offsetof(DrawRange, indexCount) == offsetof(VkMultiDrawIndexedInfoEXT, indexCount) &&
        offsetof(DrawRange, baseVertex) == offsetof(VkMultiDrawIndexedInfoEXT, vertexOffset));
    if (!PrepareDraw(true))
        return;
    if (count > 1 && m_device->caps.multiDraw)
        g_vk.vkCmdDrawMultiIndexedEXT(m_cmd, count, reinterpret_cast<const VkMultiDrawIndexedInfoEXT*>(ranges), 1, 0,
            sizeof(VkMultiDrawIndexedInfoEXT), nullptr);
    else
        for (u32 i = 0; i < count; ++i)
            g_vk.vkCmdDrawIndexed(m_cmd, ranges[i].indexCount, 1, ranges[i].firstIndex, ranges[i].baseVertex, i);
}

void Context::Draw(u32 vertexCount, u32 startVertex)
{
    if (vertexCount && PrepareDraw(false))
        g_vk.vkCmdDraw(m_cmd, vertexCount, 1, startVertex, 0);
}

void Context::DrawIndexedInstanced(u32 indexCountPerInstance, u32 instanceCount, u32 startIndex,
    int baseVertex, u32 startInstance)
{
    if (indexCountPerInstance && instanceCount && PrepareDraw(true))
        g_vk.vkCmdDrawIndexed(m_cmd, indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);
}

void Context::Dispatch(u32 x, u32 y, u32 z)
{
    if (x && y && z && PrepareDispatch())
        g_vk.vkCmdDispatch(m_cmd, x, y, z);
}

namespace
{
// The bytes of an argument buffer and the barrier that orders the writes that produced them.
bool ArgumentBuffer(Context& c, gvk::Buffer* args, u32 offset, u32 bytes, VkBuffer& buffer, VkDeviceSize& at)
{
    if (!args)
        return false;
    const bool ahead = c.Ahead();
    Resource* r = AsResource(args);
    if (u64(offset) + bytes > r->byteWidth || (offset & 3))
        return false;
    buffer = r->BufferHandle(ahead);
    at = r->BufferBase(ahead) + offset;
    if (r->gpuWritten)
        c.RequireBuffer(r, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    return buffer != VK_NULL_HANDLE;
}
} // namespace

void Context::DispatchIndirect(gvk::Buffer* args, u32 offset)
{
    VkBuffer buffer;
    VkDeviceSize at;
    if (!Cmd() || !ArgumentBuffer(*this, args, offset, 12, buffer, at))
        return;
    if (PrepareDispatch())
        g_vk.vkCmdDispatchIndirect(m_cmd, buffer, at);
}

void Context::IndirectCount(bool indexed, gvk::Buffer* args, u32 offset, u32 maxCount, gvk::Buffer* count, u32 countOffset)
{
    if (!maxCount)
        return;
    const u32 stride = indexed ? 20 : 16;
    VkBuffer buffer, countBuffer = VK_NULL_HANDLE;
    VkDeviceSize at, countAt = 0;
    if (!Cmd() || !ArgumentBuffer(*this, args, offset, stride * maxCount, buffer, at))
        return;
    if (count && !ArgumentBuffer(*this, count, countOffset, 4, countBuffer, countAt))
        return;
    applied.hazardsDirty = true;
    if (!PrepareDraw(indexed))
        return;
    if (countBuffer)
    {
        if (indexed)
            g_vk.vkCmdDrawIndexedIndirectCount(m_cmd, buffer, at, countBuffer, countAt, maxCount, stride);
        else
            g_vk.vkCmdDrawIndirectCount(m_cmd, buffer, at, countBuffer, countAt, maxCount, stride);
    }
    else if (indexed)
        g_vk.vkCmdDrawIndexedIndirect(m_cmd, buffer, at, maxCount, stride);
    else
        g_vk.vkCmdDrawIndirect(m_cmd, buffer, at, maxCount, stride);
}

// ================================================================================================
// Input assembler
// ================================================================================================

void Context::IASetInputLayout(gvk::InputLayout* layout)
{
    if (Bind(inputLayout, layout))
    {
        applied.vertexInputDirty = true;
        if (!m_device->vertexInputDynamic)
            applied.pipelineDirty = true;
    }
}

void Context::IASetVertexBuffers(u32 start, u32 num, gvk::Buffer* const* buffers, const u32* strides,
    const u32* offsets)
{
    if (!ClampRange(start, num, kMaxVBs, "vertex buffer"))
        return;
    for (u32 i = 0; i < num; ++i)
    {
        VertexBufferBinding& vb = vbs[start + i];
        gvk::Buffer* b = buffers ? buffers[i] : nullptr;
        const u32 stride = strides ? strides[i] : 0;
        const u32 offset = offsets ? offsets[i] : 0;
        if (Bind(vb.buffer, b))
        {
            const u32 bit = 1u << (start + i);
            boundVBs = b ? boundVBs | bit : boundVBs & ~bit;
            movingVBs = b && AsResource(b)->Versioned() ? movingVBs | bit : movingVBs & ~bit;
            applied.vbDirty = true;
            applied.readsDirty = true;
        }
        if (vb.stride != stride)
        {
            vb.stride = stride;
            applied.vbDirty = true;
            applied.vertexInputDirty = true;
        }
        if (vb.offset != offset)
        {
            vb.offset = offset;
            applied.vbDirty = true;
        }
    }
}

void Context::IASetIndexBuffer(gvk::Buffer* buffer, gvk::Format format, u32 offset)
{
    bool changed = Bind(indexBuffer, buffer);
    if (changed)
        applied.readsDirty = true;
    if (format != indexFormat || offset != indexOffset)
        changed = true;
    indexFormat = format;
    indexOffset = offset;
    if (changed)
        applied.ibDirty = true;
}

void Context::IASetPrimitiveTopology(gvk::PrimitiveTopology newTopology)
{
    topology = newTopology;
}

// ================================================================================================
// Shader stages
// ================================================================================================

u64 Context::Frame()
{
    if (m_deferred && !holdsFrame)
    {
        m_device->HoldFrame();
        holdsFrame = true;
    }
    return m_device->RecordFrame();
}

bool Context::WriteConstants(const void* data, u32 bytes, gvk::Constants& constants)
{
    return WriteFrameConstants(upload, Frame(), data, bytes, constants);
}

void Context::SetConstants(const gvk::ConstantBinding* bindings, u32 count)
{
    for (u32 i = 0; i < count; ++i)
    {
        const gvk::ConstantBinding& b = bindings[i];
        if (b.slot >= kMaxCBs)
        {
            Once("constant buffer slot %u is beyond the layer limit %u; ignored", b.slot, kMaxCBs);
            continue;
        }
        StageBindings& sb = stages[u32(b.stage)];
        gvk::Constants& bound = sb.cb[b.slot];
        const ShaderInterface* iface = sb.shader ? &sb.shader->iface : nullptr;
        if (iface && (iface->sharedMask >> b.slot & 1u))
            applied.sharedDirty |= b.constants != bound;
        else if (iface && (iface->cbMask >> b.slot & 1u))
        {
            // A new range means a new set, a new offset only a rebind where it is given with the set.
            const bool moved = b.constants.offset != bound.offset;
            sb.dirty |= b.constants.buffer != bound.buffer || b.constants.bytes != bound.bytes ||
                (moved && !(iface->dynamicMask >> b.slot & 1u));
            sb.offsetsDirty |= moved;
        }
        bound = b.constants;
    }
}

void Context::SetShaderResources(gvk::Stage stage, u32 start, u32 num, gvk::ShaderResourceView* const* views)
{
    if (!ClampRange(start, num, kMaxSRVs, "shader resource"))
        return;
    StageBindings& sb = stages[u32(stage)];
    for (u32 i = 0; i < num; ++i)
    {
        gvk::ShaderResourceView* view = views ? views[i] : nullptr;
        if (!Bind(sb.srv[start + i], view))
            continue;
        const u32 bit = 1u << (start + i);
        sb.srvOutputs &= ~bit;
        sb.met &= ~bit;
        if (view && CanBeOutput(AsView(view)->resource))
            sb.srvOutputs |= bit;
        if (sb.shader && (sb.shader->iface.srvMask & bit))
        {
            sb.dirty = true;
            applied.readsDirty |= stage != Stage::CS;
        }
    }
}

void Context::SetSamplers(gvk::Stage stage, u32 start, u32 num, gvk::SamplerState* const* samplers)
{
    if (!ClampRange(start, num, kMaxSamplers, "sampler"))
        return;
    StageBindings& sb = stages[u32(stage)];
    for (u32 i = 0; i < num; ++i)
    {
        if (Bind(sb.samplers[start + i], samplers ? samplers[i] : nullptr) && sb.shader &&
            (sb.shader->iface.samplerMask & (1u << (start + i))))
            sb.dirty = true;
    }
}

void Context::SetProgram(gvk::Program* next)
{
    if (next == program)
        return;
    const GraphicsStages s = next ? static_cast<Program*>(next)->Stages() : GraphicsStages{};
    SetStage(*this, Stage::VS, s.vs);
    SetStage(*this, Stage::HS, s.hs);
    SetStage(*this, Stage::DS, s.ds);
    SetStage(*this, Stage::GS, s.gs);
    SetStage(*this, Stage::PS, s.ps);
    applied.pipelineDirty = true;
    Bind(program, next);
}

void Context::CSSetShader(gvk::ComputeShader* shader)
{
    if (!Assign(computeShader, shader))
        return;
    StageBindings& sb = stages[u32(Stage::CS)];
    sb.shader = static_cast<ComputeShader*>(shader);
    sb.dirty = true;
    sb.offsetsDirty = true;
    applied.computeSetBound = false;
}

void Context::CSSetUnorderedAccessViews(u32 start, u32 num, gvk::UnorderedAccessView* const* uavs,
    const u32* counts)
{
    if (!ClampRange(start, num, kMaxUAVs, "compute unordered access"))
        return;
    if (counts && uavs)
    {
        // Direct3D 11 ignores the count of a UAV without a hidden counter (the engine passes zeros for all).
        for (u32 i = 0; i < num; ++i)
        {
            if (counts[i] == u32(-1) || !uavs[i])
                continue;
            gvk::UnorderedAccessViewDesc d{};
            uavs[i]->GetDesc(&d);
            if (d.ViewDimension == gvk::UAV_DIMENSION_BUFFER &&
                (d.Buffer.Flags & (gvk::BUFFER_UAV_FLAG_APPEND | gvk::BUFFER_UAV_FLAG_COUNTER)))
            {
                Once("! UAV initial counts are ignored (append/counter UAVs are not supported)");
                break;
            }
        }
    }
    for (u32 i = 0; i < num; ++i)
    {
        if (Assign(csUavs[start + i], uavs ? uavs[i] : nullptr))
            stages[u32(Stage::CS)].dirty = true;
    }
}

// ================================================================================================
// Rasterizer
// ================================================================================================

void Context::RSSetState(gvk::RasterizerState* state)
{
    if (state == rasterState)
        return;
    const RasterizerState* before = rasterState ? static_cast<RasterizerState*>(rasterState) : DefaultRaster();
    Bind(rasterState, state);
    const RasterizerState* after = rasterState ? static_cast<RasterizerState*>(rasterState) : DefaultRaster();
    applied.rasterDirty = true;
    if (before->scissor != after->scissor)
        applied.viewportDirty = true;
    if ((!m_device->eds3Polygon && before->polygon != after->polygon) ||
        (!m_device->eds3DepthClamp && before->depthClamp != after->depthClamp))
        applied.pipelineDirty = true;
}

void Context::RSSetViewports(u32 num, const gvk::Viewport* newViewports)
{
    if (!newViewports)
        num = 0;
    if (num > kMaxViewports)
    {
        Once("more viewports than the layer supports; clamped");
        num = kMaxViewports;
    }
    if (num == numViewports && (!num || std::memcmp(viewports, newViewports, num * sizeof(gvk::Viewport)) == 0))
        return;
    if (num)
        std::memcpy(viewports, newViewports, num * sizeof(gvk::Viewport));
    numViewports = num;
    applied.viewportDirty = true;
}

void Context::RSSetScissorRects(u32 num, const gvk::Rect* rects)
{
    if (!rects)
        num = 0;
    if (num > kMaxViewports)
    {
        Once("more scissor rects than the layer supports; clamped");
        num = kMaxViewports;
    }
    if (num == numScissors && (!num || std::memcmp(scissors, rects, num * sizeof(gvk::Rect)) == 0))
        return;
    if (num)
        std::memcpy(scissors, rects, num * sizeof(gvk::Rect));
    numScissors = num;
    applied.viewportDirty = true;
}

// ================================================================================================
// Output merger
// ================================================================================================

namespace
{
void BindTargets(Context& c, u32 num, gvk::RenderTargetView* const* newRtvs, gvk::DepthStencilView* newDsv, bool& changedOut)
{
    if (num > kMaxRTVs)
    {
        Once("more render targets than allowed; clamped");
        num = kMaxRTVs;
    }
    const auto replace = [&c](auto*& slot, auto* view) {
        if (slot == view)
            return false;
        if (slot)
            c.TargetChanged(AsView(slot));
        if (view)
            c.TargetChanged(AsView(view));
        return Assign(slot, view);
    };
    bool changed = false;
    for (u32 i = 0; i < kMaxRTVs; ++i)
        changed |= replace(c.rtvs[i], i < num && newRtvs ? newRtvs[i] : nullptr);
    changed |= replace(c.dsv, newDsv);
    if (c.numRTVs != num)
        changed = true;
    c.numRTVs = num;
    changedOut = changed;
}
} // namespace

void Context::BeginPass(const gvk::PassDesc& desc)
{
    const u32 count = (std::min)(u32(desc.colorCount), kMaxRTVs);
    gvk::RenderTargetView* views[kMaxRTVs]{};
    for (u32 i = 0; i < count; ++i)
        views[i] = desc.color[i].view;
    // The clears the pass before left without a rendering are this pass's first loads where it names their views;
    // the rest are carried out before its attachments go.
    if (m_rendering && !m_targetsDirty)
        FlushPassLoads();
    else
        KeepPassLoads();
    pass = PassOps{};
    bool changed = false;
    BindTargets(*this, count, views, desc.depth.view, changed);
    TakeKeptClears();
    if (changed)
    {
        m_targetsDirty = true;
        applied.pipelineDirty = true;
        applied.hazardsDirty = true;
        applied.depthDirty = true;     // depth test follows whether a DSV is bound
        applied.blendDirty = true;     // attachment count
    }
    SetPassRate(desc.rate);
    for (u32 i = 0; i < count; ++i)
    {
        const gvk::PassColor& c = desc.color[i];
        if (!c.view)
            continue;
        if (c.load == gvk::LoadOp::Clear)
        {
            View* v = AsView(c.view);
            const VkFormat format = v->viewInfo.format ? v->viewInfo.format : v->resource->imageInfo.format;
            pass.colorClear |= 1u << i;
            pass.color[i].color = ColorValue(format, c.clear);
        }
        else if (c.load == gvk::LoadOp::Discard)
        {
            pass.colorClear &= ~(1u << i);
            pass.colorDiscard |= 1u << i;
        }
        if (c.store == gvk::StoreOp::Discard)
            pass.colorDontStore |= 1u << i;
    }
    if (const gvk::PassDepth& d = desc.depth; d.view)
    {
        const VkImageAspectFlags aspects = AsView(d.view)->resource->aspect;
        const auto plane = [&](VkImageAspectFlagBits bit, gvk::LoadOp load, gvk::StoreOp store) {
            if (!(aspects & bit))
                return;
            if (load == gvk::LoadOp::Clear)
            {
                pass.depthClear |= bit;
                if (bit == VK_IMAGE_ASPECT_DEPTH_BIT)
                    pass.depth.depthStencil.depth = std::clamp(d.clearDepth, 0.f, 1.f);
                else
                    pass.depth.depthStencil.stencil = d.clearStencil;
            }
            else if (load == gvk::LoadOp::Discard)
            {
                pass.depthClear &= ~VkImageAspectFlags(bit);
                pass.depthDiscard |= bit;
            }
            if (store == gvk::StoreOp::Discard)
                pass.depthDontStore |= bit;
        };
        plane(VK_IMAGE_ASPECT_DEPTH_BIT, d.depthLoad, d.depthStore);
        plane(VK_IMAGE_ASPECT_STENCIL_BIT, d.stencilLoad, d.stencilStore);
    }
    // Attachments a rendering still open renders to: their clears go into it now.
    if (m_rendering && !m_targetsDirty)
        FlushPassLoads();
}

void Context::EndPass()
{
    // A clear no rendering took waits for the pass that names its view next.
    if (m_rendering && !m_targetsDirty)
        FlushPassLoads();
    else
        KeepPassLoads();
    pass = PassOps{};
    bool changed = false;
    BindTargets(*this, 0, nullptr, nullptr, changed);
    if (changed)
    {
        m_targetsDirty = true;
        applied.pipelineDirty = true;
        applied.hazardsDirty = true;
        applied.depthDirty = true;
        applied.blendDirty = true;
    }
    // Nothing of the rate outlives its pass; the command buffer's rate is set again only when a draw needs another.
    shadingRate = 0;
    rateCombiner = 0;
    shadingRateImage = false;
    if (Assign(rateImage, static_cast<gvk::Resource*>(nullptr)))
        m_targetsDirty = true;
}

void Context::SetPassRate(const gvk::PassRate& in)
{
    const gvk::PassRate rate = m_device->caps.shadingRate ? in : gvk::PassRate{};
    gvk::Resource* image = rate.combiner != 0 ? rate.image : nullptr;
    if (begunRate.base != rate.base || begunRate.combiner != rate.combiner)
        applied.rateDirty = true;
    if (Assign(begunRate.image, image))
    {
        // The rate image is an attachment of the rendering: a new one begins a new rendering.
        applied.rateDirty = true;
        applied.pipelineDirty = true;
        applied.hazardsDirty = true;
    }
    begunRate.base = rate.base;
    begunRate.combiner = rate.combiner;
    shadingRate = rate.base;
    rateCombiner = rate.combiner;
    shadingRateImage = image != nullptr;
    if (Assign(rateImage, image))
        m_targetsDirty = true;
}

void Context::OMSetBlendState(gvk::BlendState* state, const float factor[4], u32 mask)
{
    if (Bind(blendState, state))
    {
        applied.blendDirty = true;
        applied.multisampleDirty = true; // alpha to coverage
        if (!m_device->eds3Blend || !m_device->eds3AlphaToCoverage)
            applied.pipelineDirty = true;
    }
    static const float kDefaultFactor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const float* f = factor ? factor : kDefaultFactor;
    if (std::memcmp(blendFactor, f, sizeof(blendFactor)) != 0)
    {
        std::memcpy(blendFactor, f, sizeof(blendFactor));
        applied.blendFactorDirty = true;
    }
    if (mask != sampleMask)
    {
        sampleMask = mask;
        applied.multisampleDirty = true;
        if (!m_device->eds3SampleMask)
            applied.pipelineDirty = true;
    }
}

void Context::OMSetDepthStencilState(gvk::DepthStencilState* state, u32 ref)
{
    if (Bind(depthState, state))
        applied.depthDirty = true;
    if (ref != stencilRef)
    {
        stencilRef = ref;
        applied.stencilRefDirty = true;
    }
}

// ================================================================================================
// Stream output, predication, context type
// ================================================================================================

gvk::DeviceContextType Context::GetType()
{
    return m_deferred ? gvk::DEVICE_CONTEXT_DEFERRED : gvk::DEVICE_CONTEXT_IMMEDIATE;
}

// ---- sections of the native passes (vk_api.h SaveComputeSection) ---------------------------------

void Context::SaveSection(u32 srvs, u32 uavs)
{
    SavedSection& s = sections.emplace_back();
    s.srvCount = (std::min)(srvs, kMaxSRVs);
    s.uavCount = (std::min)(uavs, kMaxUAVs);
    const StageBindings& cs = stages[u32(Stage::CS)];
    s.shader = computeShader;
    if (s.shader)
        s.shader->AddRef();
    GetRange(cs.srv, s.srvCount, s.srvs.data());
    GetRange(csUavs, s.uavCount, s.uavs.data());
    s.constants = cs.cb[0];
    GetRange(cs.samplers, u32(s.samplers.size()), s.samplers.data());
}

void Context::RestoreSection()
{
    if (sections.empty())
        return;
    SavedSection s = sections.back();
    sections.pop_back();
    CSSetUnorderedAccessViews(0, s.uavCount, s.uavs.data(), nullptr);
    SetShaderResources(Stage::CS, 0, s.srvCount, s.srvs.data());
    const gvk::ConstantBinding constants{s.constants, 0, Stage::CS};
    SetConstants(&constants, 1);
    SetSamplers(Stage::CS, 0, u32(s.samplers.size()), s.samplers.data());
    CSSetShader(s.shader);
    const auto release = [](auto* object) {
        if (object)
            object->Release();
    };
    release(s.shader);
    for (auto* view : s.srvs)
        release(view);
    for (auto* view : s.uavs)
        release(view);
    for (auto* sampler : s.samplers)
        release(sampler);
}

} // namespace gvk::impl
