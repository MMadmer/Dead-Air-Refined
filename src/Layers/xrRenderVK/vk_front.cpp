// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The writer of the command stream: the immediate context the engine holds while the recording thread runs
// (vk_stream.h). Calls become commands; what must answer at once (maps, queries, readbacks) answers here.
#include "vk_layer.h"

#include <cstring>

namespace xrvk
{
namespace
{
// Engine array setters: up to D3D11's slot count per call.
constexpr UINT kMaxArray = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; // 128

template <class T>
using ArraySetter = void (STDMETHODCALLTYPE Context::*)(UINT, UINT, T* const*);

template <class T, ArraySetter<T> M>
struct SetArray final : StreamCommand
{
    UINT start = 0, num = 0;
    T* items[1];
    static void Exec(Context& c, StreamCommand* self)
    {
        auto* cmd = static_cast<SetArray*>(self);
        (c.*M)(cmd->start, cmd->num, cmd->items);
    }
};

template <class T, ArraySetter<T> M>
void PushArray(CommandStream* stream, UINT start, UINT num, T* const* items)
{
    using Cmd = SetArray<T, M>;
    num = (std::min)(num, kMaxArray);
    const size_t bytes = sizeof(Cmd) + size_t(num ? num - 1 : 0) * sizeof(T*);
    auto* cmd = new (stream->Reserve(bytes)) Cmd();
    cmd->run = &Cmd::Exec;
    cmd->start = start;
    cmd->num = num;
    if (items)
        std::memcpy(cmd->items, items, num * sizeof(T*));
    else
        std::memset(cmd->items, 0, num * sizeof(T*));
    stream->Commit(cmd, bytes);
}

void FillMapped(D3D11_MAPPED_SUBRESOURCE* mapped, void* data, u64 rowPitch, u64 depthPitch)
{
    mapped->pData = data;
    mapped->RowPitch = UINT(rowPitch);
    mapped->DepthPitch = UINT(depthPitch);
}

Query* AsQuery(ID3D11Asynchronous* async)
{
    return static_cast<Query*>(static_cast<ID3D11Query*>(async));
}

bool IsOcclusion(D3D11_QUERY type)
{
    return type == D3D11_QUERY_OCCLUSION || type == D3D11_QUERY_OCCLUSION_PREDICATE;
}

// A wide label for the recording thread (debug labels and -vkstats scopes only).
struct Label
{
    wchar_t text[128];
    explicit Label(const wchar_t* name)
    {
        size_t n = 0;
        if (name)
        {
            for (; n + 1 < std::size(text) && name[n]; ++n)
                text[n] = name[n];
        }
        text[n] = 0;
    }
};
} // namespace

// ---- annotation ---------------------------------------------------------------------------------

class FrontContext::Annotation final : public ID3DUserDefinedAnnotation
{
public:
    explicit Annotation(FrontContext* owner) : m_owner(owner) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override { return m_owner->QueryInterface(riid, object); }
    ULONG STDMETHODCALLTYPE AddRef() override { return m_owner->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return m_owner->Release(); }
    INT STDMETHODCALLTYPE BeginEvent(LPCWSTR name) override
    {
        if (Wanted())
            m_owner->m_stream->Run([label = Label(name)](Context& c) { c.PushLabel(label.text); });
        return m_depth++;
    }
    INT STDMETHODCALLTYPE EndEvent() override
    {
        if (!m_depth)
            return -1;
        --m_depth;
        if (Wanted())
            m_owner->m_stream->Run([](Context& c) { c.PopLabel(); });
        return m_depth;
    }
    void STDMETHODCALLTYPE SetMarker(LPCWSTR name) override
    {
        if (m_owner->m_device->labels)
            m_owner->m_stream->Run([label = Label(name)](Context& c) { c.Marker(label.text); });
    }
    BOOL STDMETHODCALLTYPE GetStatus() override { return m_owner->m_device->labels && g_vk.vkCmdBeginDebugUtilsLabelEXT; }

private:
    // Labels name command buffer regions for capture tools and the scopes of -vkstats; nothing else reads them.
    bool Wanted() const { return m_owner->m_device->labels || m_owner->m_device->stats; }
    FrontContext* m_owner;
    INT m_depth = 0;
};

// ---- lifetime -----------------------------------------------------------------------------------

FrontContext::FrontContext(Device* device, Context* target, CommandStream* stream)
    : m_device(device), m_target(target), m_stream(stream)
{
    m_upload.Init(&device->uploadPages);
    m_annotation = new (std::nothrow) Annotation(this);
}

FrontContext::~FrontContext()
{
    delete m_annotation;
}

HRESULT STDMETHODCALLTYPE FrontContext::QueryInterface(REFIID riid, void** object)
{
    if (!object)
        return E_POINTER;
    *object = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D11DeviceChild) || riid == __uuidof(ID3D11DeviceContext))
    {
        *object = static_cast<ID3D11DeviceContext*>(this);
        AddRef();
        return S_OK;
    }
    if (riid == __uuidof(ID3DUserDefinedAnnotation) && m_annotation)
    {
        *object = static_cast<ID3DUserDefinedAnnotation*>(m_annotation);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE FrontContext::AddRef()
{
    return m_refs.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE FrontContext::Release()
{
    // The device owns the front (it goes with the recording thread at the device's shutdown).
    const ULONG refs = m_refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
    return refs;
}

void STDMETHODCALLTYPE FrontContext::GetDevice(ID3D11Device** device)
{
    if (!device)
        return;
    *device = m_device;
    m_device->AddRef();
}

HRESULT STDMETHODCALLTYPE FrontContext::GetPrivateData(REFGUID guid, UINT* size, void* data)
{
    return m_target->GetPrivateData(guid, size, data);
}

HRESULT STDMETHODCALLTYPE FrontContext::SetPrivateData(REFGUID guid, UINT size, const void* data)
{
    return m_target->SetPrivateData(guid, size, data);
}

HRESULT STDMETHODCALLTYPE FrontContext::SetPrivateDataInterface(REFGUID guid, const IUnknown* data)
{
    return m_target->SetPrivateDataInterface(guid, data);
}

// ---- bindings -----------------------------------------------------------------------------------

#define XRVK_FRONT_ARRAY(Name, Type)                                                                                  \
    void STDMETHODCALLTYPE FrontContext::Name(UINT start, UINT num, Type* const* items)                               \
    {                                                                                                                \
        PushArray<Type, &Context::Name>(m_stream, start, num, items);                                                \
    }
XRVK_FRONT_ARRAY(VSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(PSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(GSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(HSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(DSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(CSSetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_ARRAY(VSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(PSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(GSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(HSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(DSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(CSSetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_ARRAY(VSSetSamplers, ID3D11SamplerState)
XRVK_FRONT_ARRAY(PSSetSamplers, ID3D11SamplerState)
XRVK_FRONT_ARRAY(GSSetSamplers, ID3D11SamplerState)
XRVK_FRONT_ARRAY(HSSetSamplers, ID3D11SamplerState)
XRVK_FRONT_ARRAY(DSSetSamplers, ID3D11SamplerState)
XRVK_FRONT_ARRAY(CSSetSamplers, ID3D11SamplerState)
#undef XRVK_FRONT_ARRAY

// Class instances are not supported by the layer: the shader alone goes over.
#define XRVK_FRONT_SHADER(Name, Type)                                                                                 \
    void STDMETHODCALLTYPE FrontContext::Name(Type* shader, ID3D11ClassInstance* const*, UINT)                       \
    {                                                                                                                \
        m_stream->Run([shader](Context& c) { c.Context::Name(shader, nullptr, 0); });                                \
    }
XRVK_FRONT_SHADER(VSSetShader, ID3D11VertexShader)
XRVK_FRONT_SHADER(PSSetShader, ID3D11PixelShader)
XRVK_FRONT_SHADER(GSSetShader, ID3D11GeometryShader)
XRVK_FRONT_SHADER(HSSetShader, ID3D11HullShader)
XRVK_FRONT_SHADER(DSSetShader, ID3D11DomainShader)
XRVK_FRONT_SHADER(CSSetShader, ID3D11ComputeShader)
#undef XRVK_FRONT_SHADER

void STDMETHODCALLTYPE FrontContext::IASetInputLayout(ID3D11InputLayout* layout)
{
    m_stream->Run([layout](Context& c) { c.Context::IASetInputLayout(layout); });
}

void STDMETHODCALLTYPE FrontContext::IASetVertexBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers, const UINT* strides,
    const UINT* offsets)
{
    struct Cmd final : StreamCommand
    {
        UINT start = 0, num = 0;
        ID3D11Buffer* buffers[kMaxVBs];
        UINT strides[kMaxVBs];
        UINT offsets[kMaxVBs];
        static void Exec(Context& c, StreamCommand* self)
        {
            auto* cmd = static_cast<Cmd*>(self);
            c.Context::IASetVertexBuffers(cmd->start, cmd->num, cmd->buffers, cmd->strides, cmd->offsets);
        }
    };
    num = (std::min)(num, kMaxVBs);
    auto* cmd = new (m_stream->Reserve(sizeof(Cmd))) Cmd();
    cmd->run = &Cmd::Exec;
    cmd->start = start;
    cmd->num = num;
    for (UINT i = 0; i < num; ++i)
    {
        cmd->buffers[i] = buffers ? buffers[i] : nullptr;
        cmd->strides[i] = strides ? strides[i] : 0;
        cmd->offsets[i] = offsets ? offsets[i] : 0;
    }
    m_stream->Commit(cmd, sizeof(Cmd));
}

void STDMETHODCALLTYPE FrontContext::IASetIndexBuffer(ID3D11Buffer* buffer, DXGI_FORMAT format, UINT offset)
{
    m_stream->Run([buffer, format, offset](Context& c) { c.Context::IASetIndexBuffer(buffer, format, offset); });
}

void STDMETHODCALLTYPE FrontContext::IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY topology)
{
    m_stream->Run([topology](Context& c) { c.Context::IASetPrimitiveTopology(topology); });
}

void STDMETHODCALLTYPE FrontContext::SOSetTargets(UINT num, ID3D11Buffer* const* targets, const UINT* offsets)
{
    std::array<ID3D11Buffer*, D3D11_SO_BUFFER_SLOT_COUNT> t{};
    std::array<UINT, D3D11_SO_BUFFER_SLOT_COUNT> o{};
    num = (std::min)(num, UINT(D3D11_SO_BUFFER_SLOT_COUNT));
    for (UINT i = 0; i < num; ++i)
    {
        t[i] = targets ? targets[i] : nullptr;
        o[i] = offsets ? offsets[i] : 0;
    }
    m_stream->Run([num, t, o](Context& c) { c.Context::SOSetTargets(num, t.data(), o.data()); });
}

void STDMETHODCALLTYPE FrontContext::OMSetRenderTargets(UINT num, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv)
{
    struct Cmd final : StreamCommand
    {
        UINT num = 0;
        ID3D11DepthStencilView* dsv = nullptr;
        ID3D11RenderTargetView* rtvs[kMaxRTVs];
        static void Exec(Context& c, StreamCommand* self)
        {
            auto* cmd = static_cast<Cmd*>(self);
            c.Context::OMSetRenderTargets(cmd->num, cmd->rtvs, cmd->dsv);
        }
    };
    num = (std::min)(num, kMaxRTVs);
    auto* cmd = new (m_stream->Reserve(sizeof(Cmd))) Cmd();
    cmd->run = &Cmd::Exec;
    cmd->num = num;
    cmd->dsv = dsv;
    for (UINT i = 0; i < num; ++i)
        cmd->rtvs[i] = rtvs ? rtvs[i] : nullptr;
    m_stream->Commit(cmd, sizeof(Cmd));
}

void STDMETHODCALLTYPE FrontContext::OMSetRenderTargetsAndUnorderedAccessViews(UINT numRTVs, ID3D11RenderTargetView* const* rtvs,
    ID3D11DepthStencilView* dsv, UINT uavStart, UINT numUAVs, ID3D11UnorderedAccessView* const* uavs, const UINT* initialCounts)
{
    struct State
    {
        UINT numRTVs, uavStart, numUAVs;
        ID3D11DepthStencilView* dsv;
        ID3D11RenderTargetView* rtvs[kMaxRTVs];
        ID3D11UnorderedAccessView* uavs[D3D11_1_UAV_SLOT_COUNT];
        UINT counts[D3D11_1_UAV_SLOT_COUNT];
        bool hasCounts;
    };
    State s;
    s.numRTVs = numRTVs == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL ? numRTVs : (std::min)(numRTVs, kMaxRTVs);
    s.dsv = dsv;
    if (s.numRTVs != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL)
    {
        for (UINT i = 0; i < s.numRTVs; ++i)
            s.rtvs[i] = rtvs ? rtvs[i] : nullptr;
    }
    s.uavStart = uavStart;
    s.numUAVs = numUAVs == D3D11_KEEP_UNORDERED_ACCESS_VIEWS ? numUAVs : (std::min)(numUAVs, UINT(D3D11_1_UAV_SLOT_COUNT));
    s.hasCounts = initialCounts != nullptr;
    if (s.numUAVs != D3D11_KEEP_UNORDERED_ACCESS_VIEWS)
    {
        for (UINT i = 0; i < s.numUAVs; ++i)
        {
            s.uavs[i] = uavs ? uavs[i] : nullptr;
            s.counts[i] = initialCounts ? initialCounts[i] : ~0u;
        }
    }
    m_stream->Run([s](Context& c) {
        c.Context::OMSetRenderTargetsAndUnorderedAccessViews(s.numRTVs, s.rtvs, s.dsv, s.uavStart, s.numUAVs, s.uavs,
            s.hasCounts ? s.counts : nullptr);
    });
}

void STDMETHODCALLTYPE FrontContext::CSSetUnorderedAccessViews(UINT start, UINT num, ID3D11UnorderedAccessView* const* uavs,
    const UINT* initialCounts)
{
    struct Cmd final : StreamCommand
    {
        UINT start = 0, num = 0;
        bool hasCounts = false;
        ID3D11UnorderedAccessView* uavs[kMaxUAVs];
        UINT counts[kMaxUAVs];
        static void Exec(Context& c, StreamCommand* self)
        {
            auto* cmd = static_cast<Cmd*>(self);
            c.Context::CSSetUnorderedAccessViews(cmd->start, cmd->num, cmd->uavs, cmd->hasCounts ? cmd->counts : nullptr);
        }
    };
    num = (std::min)(num, kMaxUAVs);
    auto* cmd = new (m_stream->Reserve(sizeof(Cmd))) Cmd();
    cmd->run = &Cmd::Exec;
    cmd->start = start;
    cmd->num = num;
    cmd->hasCounts = initialCounts != nullptr;
    for (UINT i = 0; i < num; ++i)
    {
        cmd->uavs[i] = uavs ? uavs[i] : nullptr;
        cmd->counts[i] = initialCounts ? initialCounts[i] : ~0u;
    }
    m_stream->Commit(cmd, sizeof(Cmd));
}

void STDMETHODCALLTYPE FrontContext::OMSetBlendState(ID3D11BlendState* state, const FLOAT factor[4], UINT sampleMask)
{
    std::array<FLOAT, 4> f{1.f, 1.f, 1.f, 1.f};
    if (factor)
        std::memcpy(f.data(), factor, sizeof(f));
    m_stream->Run([state, f, sampleMask](Context& c) { c.Context::OMSetBlendState(state, f.data(), sampleMask); });
}

void STDMETHODCALLTYPE FrontContext::OMSetDepthStencilState(ID3D11DepthStencilState* state, UINT stencilRef)
{
    m_stream->Run([state, stencilRef](Context& c) { c.Context::OMSetDepthStencilState(state, stencilRef); });
}

void STDMETHODCALLTYPE FrontContext::RSSetState(ID3D11RasterizerState* state)
{
    m_stream->Run([state](Context& c) { c.Context::RSSetState(state); });
}

void STDMETHODCALLTYPE FrontContext::RSSetViewports(UINT num, const D3D11_VIEWPORT* viewports)
{
    if (!viewports)
        num = 0;
    num = (std::min)(num, kMaxViewports);
    if (num <= 1)
    {
        const D3D11_VIEWPORT v = num ? viewports[0] : D3D11_VIEWPORT{};
        m_stream->Run([num, v](Context& c) { c.Context::RSSetViewports(num, num ? &v : nullptr); });
        return;
    }
    std::array<D3D11_VIEWPORT, kMaxViewports> v{};
    std::memcpy(v.data(), viewports, num * sizeof(D3D11_VIEWPORT));
    m_stream->Run([num, v](Context& c) { c.Context::RSSetViewports(num, v.data()); });
}

void STDMETHODCALLTYPE FrontContext::RSSetScissorRects(UINT num, const D3D11_RECT* rects)
{
    if (!rects)
        num = 0;
    num = (std::min)(num, kMaxViewports);
    if (num <= 1)
    {
        const D3D11_RECT r = num ? rects[0] : D3D11_RECT{};
        m_stream->Run([num, r](Context& c) { c.Context::RSSetScissorRects(num, num ? &r : nullptr); });
        return;
    }
    std::array<D3D11_RECT, kMaxViewports> r{};
    std::memcpy(r.data(), rects, num * sizeof(D3D11_RECT));
    m_stream->Run([num, r](Context& c) { c.Context::RSSetScissorRects(num, r.data()); });
}

void STDMETHODCALLTYPE FrontContext::SetPredication(ID3D11Predicate* predicate, BOOL value)
{
    m_stream->Run([predicate, value](Context& c) { c.Context::SetPredication(predicate, value); });
}

// ---- draws and dispatches -----------------------------------------------------------------------

void STDMETHODCALLTYPE FrontContext::Draw(UINT vertexCount, UINT startVertex)
{
    m_stream->Run([vertexCount, startVertex](Context& c) { c.Context::Draw(vertexCount, startVertex); });
}

void STDMETHODCALLTYPE FrontContext::DrawIndexed(UINT indexCount, UINT startIndex, INT baseVertex)
{
    m_stream->Run([indexCount, startIndex, baseVertex](Context& c) { c.Context::DrawIndexed(indexCount, startIndex, baseVertex); });
}

void STDMETHODCALLTYPE FrontContext::DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount, UINT startIndex,
    INT baseVertex, UINT startInstance)
{
    m_stream->Run([=](Context& c) {
        c.Context::DrawIndexedInstanced(indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);
    });
}

void STDMETHODCALLTYPE FrontContext::DrawInstanced(UINT vertexCountPerInstance, UINT instanceCount, UINT startVertex,
    UINT startInstance)
{
    m_stream->Run([=](Context& c) { c.Context::DrawInstanced(vertexCountPerInstance, instanceCount, startVertex, startInstance); });
}

void STDMETHODCALLTYPE FrontContext::DrawAuto()
{
    m_stream->Run([](Context& c) { c.Context::DrawAuto(); });
}

void STDMETHODCALLTYPE FrontContext::DrawIndexedInstancedIndirect(ID3D11Buffer* args, UINT offset)
{
    m_stream->Run([args, offset](Context& c) { c.Context::DrawIndexedInstancedIndirect(args, offset); });
}

void STDMETHODCALLTYPE FrontContext::DrawInstancedIndirect(ID3D11Buffer* args, UINT offset)
{
    m_stream->Run([args, offset](Context& c) { c.Context::DrawInstancedIndirect(args, offset); });
}

void STDMETHODCALLTYPE FrontContext::Dispatch(UINT x, UINT y, UINT z)
{
    m_stream->Run([x, y, z](Context& c) { c.Context::Dispatch(x, y, z); });
}

void STDMETHODCALLTYPE FrontContext::DispatchIndirect(ID3D11Buffer* args, UINT offset)
{
    m_stream->Run([args, offset](Context& c) { c.Context::DispatchIndirect(args, offset); });
}

// ---- clears, copies -----------------------------------------------------------------------------

void STDMETHODCALLTYPE FrontContext::ClearRenderTargetView(ID3D11RenderTargetView* rtv, const FLOAT color[4])
{
    std::array<FLOAT, 4> v{};
    if (color)
        std::memcpy(v.data(), color, sizeof(v));
    m_stream->Run([rtv, v](Context& c) { c.Context::ClearRenderTargetView(rtv, v.data()); });
}

void STDMETHODCALLTYPE FrontContext::ClearUnorderedAccessViewUint(ID3D11UnorderedAccessView* uav, const UINT values[4])
{
    std::array<UINT, 4> v{};
    if (values)
        std::memcpy(v.data(), values, sizeof(v));
    m_stream->Run([uav, v](Context& c) { c.Context::ClearUnorderedAccessViewUint(uav, v.data()); });
}

void STDMETHODCALLTYPE FrontContext::ClearUnorderedAccessViewFloat(ID3D11UnorderedAccessView* uav, const FLOAT values[4])
{
    std::array<FLOAT, 4> v{};
    if (values)
        std::memcpy(v.data(), values, sizeof(v));
    m_stream->Run([uav, v](Context& c) { c.Context::ClearUnorderedAccessViewFloat(uav, v.data()); });
}

void STDMETHODCALLTYPE FrontContext::ClearDepthStencilView(ID3D11DepthStencilView* dsv, UINT flags, FLOAT depth, UINT8 stencil)
{
    m_stream->Run([=](Context& c) { c.Context::ClearDepthStencilView(dsv, flags, depth, stencil); });
}

void FrontContext::NoteStagingWrite(ID3D11Resource* dst)
{
    Resource* r = dst ? Resource::From(dst) : nullptr;
    if (r && r->usage == D3D11_USAGE_STAGING)
        r->csWritePosition = m_stream->LastPosition();
}

void STDMETHODCALLTYPE FrontContext::CopySubresourceRegion(ID3D11Resource* dst, UINT dstSub, UINT x, UINT y, UINT z,
    ID3D11Resource* src, UINT srcSub, const D3D11_BOX* box)
{
    const bool hasBox = box != nullptr;
    const D3D11_BOX b = box ? *box : D3D11_BOX{};
    m_stream->Run([=](Context& c) { c.Context::CopySubresourceRegion(dst, dstSub, x, y, z, src, srcSub, hasBox ? &b : nullptr); });
    NoteStagingWrite(dst);
}

void STDMETHODCALLTYPE FrontContext::CopyResource(ID3D11Resource* dst, ID3D11Resource* src)
{
    m_stream->Run([dst, src](Context& c) { c.Context::CopyResource(dst, src); });
    NoteStagingWrite(dst);
}

void STDMETHODCALLTYPE FrontContext::CopyStructureCount(ID3D11Buffer* dst, UINT offset, ID3D11UnorderedAccessView* src)
{
    m_stream->Run([dst, offset, src](Context& c) { c.Context::CopyStructureCount(dst, offset, src); });
    NoteStagingWrite(dst);
}

void STDMETHODCALLTYPE FrontContext::ResolveSubresource(ID3D11Resource* dst, UINT dstSub, ID3D11Resource* src, UINT srcSub,
    DXGI_FORMAT format)
{
    m_stream->Run([=](Context& c) { c.Context::ResolveSubresource(dst, dstSub, src, srcSub, format); });
}

void STDMETHODCALLTYPE FrontContext::GenerateMips(ID3D11ShaderResourceView* srv)
{
    m_stream->Run([srv](Context& c) { c.Context::GenerateMips(srv); });
}

void STDMETHODCALLTYPE FrontContext::SetResourceMinLOD(ID3D11Resource* resource, FLOAT minLod)
{
    m_stream->Run([resource, minLod](Context& c) { c.Context::SetResourceMinLOD(resource, minLod); });
}

FLOAT STDMETHODCALLTYPE FrontContext::GetResourceMinLOD(ID3D11Resource* resource)
{
    return m_target->GetResourceMinLOD(resource);
}

// ---- updates and maps ---------------------------------------------------------------------------

void STDMETHODCALLTYPE FrontContext::UpdateSubresource(ID3D11Resource* dst, UINT dstSub, const D3D11_BOX* box, const void* data,
    UINT rowPitch, UINT depthPitch)
{
    if (!dst || !data)
        return;
    Resource* d = Resource::From(dst);
    if (!d || d->usage == D3D11_USAGE_IMMUTABLE)
        return;
    try
    {
        if (d->IsBuffer())
        {
            const UINT from = box ? box->left : 0;
            const UINT to = box ? box->right : UINT(d->byteWidth);
            if (to <= from || to > d->byteWidth)
                return;
            if (d->renamed)
            {
                // A new version with the shadow updated: no GPU copy, no split of the rendering.
                std::memcpy(d->shadow.data() + from, data, to - from);
                UploadAlloc alloc{};
                DynamicHeap* heap = m_target->dynamicHeap;
                if (!heap || !heap->Allocate(d->byteWidth, alloc, nullptr))
                {
                    heap = nullptr;
                    alloc = AllocateFrame(d->byteWidth, 256);
                    if (!alloc.cpu)
                        return;
                }
                std::memcpy(alloc.cpu, d->shadow.data(), d->byteWidth);
                d->csCurrent = {alloc, heap, d->csCurrent.version + 1};
                m_stream->Run([d, alloc, heap](Context& c) { c.SetVersion(d, alloc, heap); });
                return;
            }
            if (d->usage == D3D11_USAGE_DYNAMIC)
                return;
            const VkDeviceSize size = to - from;
            const UploadAlloc staging = AllocateFrame(size, 16);
            if (!staging.cpu)
                return;
            std::memcpy(staging.cpu, data, size_t(size));
            m_stream->Run([d, from, size, staging](Context& c) { c.UploadBuffer(d, from, size, staging); });
            return;
        }
        ImageUpload u;
        // A run of uploads without a Present (a level load) recycles frame memory as AllocateFrame does.
        if (m_textureMaps.empty())
            m_stream->EndFrameIfLong();
        if (StageImageUpload(d, dstSub, box, data, rowPitch, depthPitch, m_upload, m_stream->Frame(), u))
            m_stream->Run([d, u](Context& c) { c.UploadImage(d, u); });
    }
    catch (const std::bad_alloc&)
    {
        static constexpr char kFormat[] = "! out of memory in UpdateSubresource";
        LogOnce(kFormat, kFormat);
    }
}

HRESULT STDMETHODCALLTYPE FrontContext::Map(ID3D11Resource* resource, UINT subresource, D3D11_MAP type, UINT flags,
    D3D11_MAPPED_SUBRESOURCE* mapped)
{
    if (mapped)
        *mapped = {};
    if (!resource || !mapped)
        return E_INVALIDARG;
    m_device->Count(Device::StatMaps);
    Resource* r = Resource::From(resource);
    if (!r)
        return E_INVALIDARG;
    try
    {
        if (r->usage == D3D11_USAGE_DYNAMIC && r->IsBuffer())
        {
            if (subresource)
                return E_INVALIDARG;
            const u64 size = r->byteWidth;
            if (type == D3D11_MAP_WRITE_NO_OVERWRITE && r->csCurrent.alloc.cpu)
            {
                FillMapped(mapped, r->csCurrent.alloc.cpu, size, size);
                return S_OK;
            }
            if (type != D3D11_MAP_WRITE_DISCARD && type != D3D11_MAP_WRITE_NO_OVERWRITE)
            {
                static constexpr char kFormat[] = "Map of a dynamic buffer with type %u refused (D3D11 allows DISCARD/NO_OVERWRITE)";
                LogOnce(kFormat, kFormat, unsigned(type));
                return E_INVALIDARG;
            }
            // DISCARD renames: draws written so far keep the old version, later ones read the new one. The recording
            // thread takes the version in order and retires the old one there.
            UploadAlloc alloc{};
            DynamicHeap* heap = m_target->dynamicHeap;
            if (!heap || !heap->Allocate(size, alloc, nullptr))
            {
                heap = nullptr;
                static constexpr char kFormat[] = "~ dynamic buffer versions fall back to frame memory (out of persistent memory)";
                LogOnce(kFormat, kFormat);
                alloc = AllocateFrame(size, 256);
                if (!alloc.cpu)
                    return E_OUTOFMEMORY;
            }
            r->csCurrent = {alloc, heap, r->csCurrent.version + 1};
            m_stream->Run([r, alloc, heap](Context& c) { c.SetVersion(r, alloc, heap); });
            FillMapped(mapped, alloc.cpu, size, size);
            return S_OK;
        }
        if (r->usage == D3D11_USAGE_DYNAMIC)
        {
            if (type != D3D11_MAP_WRITE_DISCARD)
            {
                static constexpr char kFormat[] = "Map of a dynamic texture with type %u refused (D3D11 allows WRITE_DISCARD)";
                LogOnce(kFormat, kFormat, unsigned(type));
                return E_INVALIDARG;
            }
            if (!r->image || subresource >= r->footprints.size())
                return E_INVALIDARG;
            const Resource::Footprint& f = r->footprints[subresource];
            const UploadAlloc alloc = AllocateFrame(VkDeviceSize(f.depthPitch) * f.depth, 16);
            if (!alloc.cpu)
                return E_OUTOFMEMORY;
            TextureMap* entry = nullptr;
            for (TextureMap& m : m_textureMaps)
            {
                if (m.resource == r && m.subresource == subresource)
                {
                    entry = &m;
                    break;
                }
            }
            if (!entry)
                entry = &m_textureMaps.emplace_back();
            entry->resource = r;
            entry->subresource = subresource;
            entry->alloc = alloc;
            FillMapped(mapped, alloc.cpu, f.rowPitch, f.depthPitch);
            return S_OK;
        }
        if (r->usage == D3D11_USAGE_STAGING)
            return MapStaging(resource, r, subresource, type, flags, mapped);
        static constexpr char kFormat[] = "Map of a resource with usage %u refused (not DYNAMIC or STAGING)";
        LogOnce(kFormat, kFormat, unsigned(r->usage));
        return E_INVALIDARG;
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
}

HRESULT FrontContext::MapStaging(ID3D11Resource* resource, Resource* r, UINT sub, D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE* mapped)
{
    // A CPU write into staging memory orders against everything recorded: rare, done on the synchronised context.
    if (type != D3D11_MAP_READ)
        return Synced()->Map(resource, sub, type, flags, mapped);
    if (!(r->cpuAccess & D3D11_CPU_ACCESS_READ))
    {
        static constexpr char kFormat[] = "Map of a staging resource with type %u refused (CPU access 0x%X)";
        LogOnce(kFormat, kFormat, unsigned(type), r->cpuAccess);
        return E_INVALIDARG;
    }
    // The copy into it has to reach a submission before its timeline value means anything. Every D3D11 copy into
    // staging memory is a command of the stream (a native section records Vulkan alone), so its position says it.
    const u64 position = r->csWritePosition;
    if (position && position > m_stream->SubmittedThrough())
    {
        RequestSubmit(position);
        if (flags & D3D11_MAP_FLAG_DO_NOT_WAIT)
            return DXGI_ERROR_WAS_STILL_DRAWING;
        m_device->Count(Device::StatMapSubmits);
        m_stream->WaitSubmitted(position);
    }
    Device* dev = m_device;
    const u64 written = r->lastGpuWrite;
    if (written && !dev->timeline.IsComplete(dev->vk, written))
    {
        if (flags & D3D11_MAP_FLAG_DO_NOT_WAIT)
            return DXGI_ERROR_WAS_STILL_DRAWING;
        dev->Count(Device::StatMapWaits);
        dev->timeline.Wait(dev->vk, written);
    }
    const Allocation& memory = r->IsBuffer() ? r->memory : r->linearMemory;
    if (!memory.cpu)
        return E_INVALIDARG;
    if (!dev->memory.IsCoherent(memory.type))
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
        return S_OK;
    }
    if (sub >= r->footprints.size())
        return E_INVALIDARG;
    const Resource::Footprint& f = r->footprints[sub];
    FillMapped(mapped, memory.cpu + f.offset, f.rowPitch, f.depthPitch);
    return S_OK;
}

void STDMETHODCALLTYPE FrontContext::Unmap(ID3D11Resource* resource, UINT subresource)
{
    Resource* r = resource ? Resource::From(resource) : nullptr;
    if (!r || r->usage != D3D11_USAGE_DYNAMIC || r->IsBuffer())
        return;
    for (size_t i = 0; i < m_textureMaps.size(); ++i)
    {
        TextureMap& m = m_textureMaps[i];
        if (m.resource != r || m.subresource != subresource)
            continue;
        const TextureMap entry = m;
        m_textureMaps[i] = m_textureMaps.back();
        m_textureMaps.pop_back();
        m_stream->Run([entry](Context& c) { c.UploadMappedTexture(entry.resource, entry.subresource, entry.alloc); });
        return;
    }
}

void FrontContext::RequestSubmit(u64 position)
{
    // One submission asked for covers every position before it.
    if (m_submitAsked >= position)
        return;
    m_stream->Run([](Context& c) { c.Submit(); });
    m_submitAsked = m_stream->LastPosition();
    m_stream->Flush();
}

// ---- queries ------------------------------------------------------------------------------------

void STDMETHODCALLTYPE FrontContext::Begin(ID3D11Asynchronous* async)
{
    if (!async)
        return;
    Query* q = AsQuery(async);
    const D3D11_QUERY type = q->m_desc.Query;
    if (IsOcclusion(type))
    {
        if (q->csActive)
            return;
        q->csActive = true;
        q->csEnded = false;
    }
    else if (type == D3D11_QUERY_TIMESTAMP_DISJOINT)
    {
        q->csActive = true;
        q->csEnded = false;
    }
    m_stream->Run([async](Context& c) { c.Context::Begin(async); });
}

void STDMETHODCALLTYPE FrontContext::End(ID3D11Asynchronous* async)
{
    if (!async)
        return;
    Query* q = AsQuery(async);
    if (IsOcclusion(q->m_desc.Query) && !q->csActive)
        return;
    m_stream->Run([async](Context& c) { c.Context::End(async); });
    q->csActive = false;
    q->csEnded = true;
    q->csEndPosition = m_stream->LastPosition();
    // An event marks this point of the frame: the recording thread submits at it, the engine waits for it later.
    if (q->m_desc.Query == D3D11_QUERY_EVENT)
        m_stream->Flush();
}

HRESULT STDMETHODCALLTYPE FrontContext::GetData(ID3D11Asynchronous* async, void* data, UINT size, UINT flags)
{
    if (!async)
        return E_INVALIDARG;
    Query* q = AsQuery(async);
    const UINT expected = q->GetDataSize();
    if (data ? size != expected : size != 0)
        return E_INVALIDARG;
    if (m_device->lost)
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!q->csEnded || q->csActive)
        return DXGI_ERROR_INVALID_CALL;
    if (q->csEndPosition > m_stream->SubmittedThrough())
    {
        if (!(flags & D3D11_ASYNC_GETDATA_DONOTFLUSH))
        {
            m_device->Count(Device::StatQuerySubmits);
            RequestSubmit(q->csEndPosition);
        }
        m_device->Count(Device::StatQueryNotReady);
        return S_FALSE;
    }
    return ReadQueryResult(m_device, q, data, size);
}

// ---- command lists, state -----------------------------------------------------------------------

void STDMETHODCALLTYPE FrontContext::ExecuteCommandList(ID3D11CommandList* list, BOOL restoreState)
{
    if (!list)
        return;
    auto* cl = static_cast<CommandList*>(list);
    m_listReadbacks.assign(cl->pendingReadback.begin(), cl->pendingReadback.end());
    m_listQueries.assign(cl->endedQueries.begin(), cl->endedQueries.end());
    m_stream->Run([list, restoreState](Context& c) { c.Context::ExecuteCommandList(list, restoreState); });
    // The list's copies into staging memory and its queries are written here as far as the writer can tell.
    const u64 position = m_stream->LastPosition();
    for (Resource* r : m_listReadbacks)
        r->csWritePosition = position;
    for (Query* q : m_listQueries)
    {
        q->csActive = false;
        q->csEnded = true;
        q->csEndPosition = position;
    }
}

void STDMETHODCALLTYPE FrontContext::ClearState()
{
    m_stream->Run([](Context& c) { c.Context::ClearState(); });
}

void STDMETHODCALLTYPE FrontContext::Flush()
{
    m_stream->Run([](Context& c) { c.Context::Flush(); });
    m_submitAsked = m_stream->LastPosition();
    m_stream->Flush();
}

HRESULT STDMETHODCALLTYPE FrontContext::FinishCommandList(BOOL, ID3D11CommandList** list)
{
    if (!list)
        return E_INVALIDARG;
    *list = nullptr;
    return DXGI_ERROR_INVALID_CALL;
}

// ---- state queries: the recording thread catches up first ----------------------------------------

#define XRVK_FRONT_GET_ARRAY(Name, Type)                                                                              \
    void STDMETHODCALLTYPE FrontContext::Name(UINT start, UINT num, Type** items)                                    \
    {                                                                                                                \
        Synced()->Name(start, num, items);                                                                           \
    }
XRVK_FRONT_GET_ARRAY(VSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(PSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(GSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(HSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(DSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(CSGetConstantBuffers, ID3D11Buffer)
XRVK_FRONT_GET_ARRAY(VSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(PSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(GSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(HSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(DSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(CSGetShaderResources, ID3D11ShaderResourceView)
XRVK_FRONT_GET_ARRAY(VSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(PSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(GSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(HSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(DSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(CSGetSamplers, ID3D11SamplerState)
XRVK_FRONT_GET_ARRAY(CSGetUnorderedAccessViews, ID3D11UnorderedAccessView)
#undef XRVK_FRONT_GET_ARRAY

#define XRVK_FRONT_GET_SHADER(Name, Type)                                                                             \
    void STDMETHODCALLTYPE FrontContext::Name(Type** shader, ID3D11ClassInstance** inst, UINT* numInst)              \
    {                                                                                                                \
        Synced()->Name(shader, inst, numInst);                                                                       \
    }
XRVK_FRONT_GET_SHADER(VSGetShader, ID3D11VertexShader)
XRVK_FRONT_GET_SHADER(PSGetShader, ID3D11PixelShader)
XRVK_FRONT_GET_SHADER(GSGetShader, ID3D11GeometryShader)
XRVK_FRONT_GET_SHADER(HSGetShader, ID3D11HullShader)
XRVK_FRONT_GET_SHADER(DSGetShader, ID3D11DomainShader)
XRVK_FRONT_GET_SHADER(CSGetShader, ID3D11ComputeShader)
#undef XRVK_FRONT_GET_SHADER

void STDMETHODCALLTYPE FrontContext::IAGetInputLayout(ID3D11InputLayout** layout)
{
    Synced()->IAGetInputLayout(layout);
}

void STDMETHODCALLTYPE FrontContext::IAGetVertexBuffers(UINT start, UINT num, ID3D11Buffer** buffers, UINT* strides, UINT* offsets)
{
    Synced()->IAGetVertexBuffers(start, num, buffers, strides, offsets);
}

void STDMETHODCALLTYPE FrontContext::IAGetIndexBuffer(ID3D11Buffer** buffer, DXGI_FORMAT* format, UINT* offset)
{
    Synced()->IAGetIndexBuffer(buffer, format, offset);
}

void STDMETHODCALLTYPE FrontContext::IAGetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY* topology)
{
    Synced()->IAGetPrimitiveTopology(topology);
}

void STDMETHODCALLTYPE FrontContext::GetPredication(ID3D11Predicate** predicate, BOOL* value)
{
    Synced()->GetPredication(predicate, value);
}

void STDMETHODCALLTYPE FrontContext::OMGetRenderTargets(UINT num, ID3D11RenderTargetView** rtvs, ID3D11DepthStencilView** dsv)
{
    Synced()->OMGetRenderTargets(num, rtvs, dsv);
}

void STDMETHODCALLTYPE FrontContext::OMGetRenderTargetsAndUnorderedAccessViews(UINT numRTVs, ID3D11RenderTargetView** rtvs,
    ID3D11DepthStencilView** dsv, UINT uavStart, UINT numUAVs, ID3D11UnorderedAccessView** uavs)
{
    Synced()->OMGetRenderTargetsAndUnorderedAccessViews(numRTVs, rtvs, dsv, uavStart, numUAVs, uavs);
}

void STDMETHODCALLTYPE FrontContext::OMGetBlendState(ID3D11BlendState** state, FLOAT factor[4], UINT* sampleMask)
{
    Synced()->OMGetBlendState(state, factor, sampleMask);
}

void STDMETHODCALLTYPE FrontContext::OMGetDepthStencilState(ID3D11DepthStencilState** state, UINT* stencilRef)
{
    Synced()->OMGetDepthStencilState(state, stencilRef);
}

void STDMETHODCALLTYPE FrontContext::SOGetTargets(UINT num, ID3D11Buffer** targets)
{
    Synced()->SOGetTargets(num, targets);
}

void STDMETHODCALLTYPE FrontContext::RSGetState(ID3D11RasterizerState** state)
{
    Synced()->RSGetState(state);
}

void STDMETHODCALLTYPE FrontContext::RSGetViewports(UINT* num, D3D11_VIEWPORT* viewports)
{
    Synced()->RSGetViewports(num, viewports);
}

void STDMETHODCALLTYPE FrontContext::RSGetScissorRects(UINT* num, D3D11_RECT* rects)
{
    Synced()->RSGetScissorRects(num, rects);
}

// ---- contexts of the native API -----------------------------------------------------------------

ContextRef ResolveContext(ID3D11DeviceContext* context)
{
    ContextRef out;
    if (!context)
        return out;
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    const bool ours = IsLayerDevice(device);
    if (device)
        device->Release();
    if (!ours)
        return out;
    Device* d = Device::From(device);
    out.device = d;
    if (d->front && context == static_cast<ID3D11DeviceContext*>(d->front))
        out.front = d->front;
    else
        out.direct = static_cast<Context*>(context);
    return out;
}
} // namespace xrvk
