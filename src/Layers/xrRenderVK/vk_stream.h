// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The recording thread of the immediate context (vk_stream.cpp, vk_front.cpp).
//
// The game thread does not record Vulkan work. Every call it makes on the immediate context is written as a
// compact command into a chunk of the command stream; the recording thread runs the commands on the
// immediate Context, which translates them into command buffers, and the submit thread hands those to the
// queue. Three threads overlap: the game builds frame N + 1 while frame N is recorded and frame N - 1 runs on
// the GPU. What has to answer the caller at once is answered on the game thread: a new version of a
// dynamic buffer, frame memory for an upload, the state of a query, a readback that completed.
//
// Ordering rules:
// - Commands run in the order they were written; a chunk goes to the thread when it is full or at a point
//   that needs it (a present, a flush, a synchronisation, an idle thread).
// - An object whose last reference goes is destroyed by the recording thread after every command written
//   before (Device::Bury): commands hold no references of their own.
// - Frame memory of the writer is tagged with the frame the recording thread uses it in: the writer counts
//   the frames it hands over (presents and forced frame ends) and the recording thread ends exactly those,
//   so the writer is in frame F while the thread runs its commands in frame F. The writer stays at most one
//   frame ahead (Throttle).
// - A position is a chunk's sequence and a command's index in it. `SubmittedThrough` is the position up to
//   which every command reached a submission: a query or a readback written at an earlier position has its
//   timeline value.
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>

namespace xrvk
{
class Context;
class Device;

// A recorded call. `run` executes it on the immediate Context and destroys it.
struct StreamCommand
{
    void (*run)(Context& context, StreamCommand* self) = nullptr;
    u32 size = 0; // bytes to the next command
};

class CommandStream
{
public:
    static constexpr u32 kChunkBytes = 32u << 10;
    static constexpr u32 kAlign = 16;
    static constexpr u32 kIndexBits = 20;
    static constexpr u64 kChunkEnd = (1ull << kIndexBits) - 1;
    static constexpr u64 Position(u64 seq, u64 index) { return seq << kIndexBits | index; }

    explicit CommandStream(Device* device) : m_device(device) {}
    ~CommandStream();
    CommandStream(const CommandStream&) = delete;
    CommandStream& operator=(const CommandStream&) = delete;

    bool Start(Context* target);
    // Runs everything written, then ends the thread; objects buried meanwhile are destroyed here.
    void Stop();
    bool Running() const { return m_running.load(std::memory_order_acquire); }
    bool OnRecordingThread() const { return std::this_thread::get_id() == m_threadId; }

    // ---- writing (the thread that drives the immediate context) ----
    // Room for a command of `bytes`; the caller constructs it there and calls Commit.
    void* Reserve(size_t bytes)
    {
        const size_t size = (bytes + kAlign - 1) & ~size_t(kAlign - 1);
        if (!m_open || m_open->used + size > kChunkBytes)
            Rotate();
        return m_open->data + m_open->used;
    }
    void Commit(StreamCommand* command, size_t bytes)
    {
        command->size = u32((bytes + kAlign - 1) & ~size_t(kAlign - 1));
        m_lastPosition = Position(m_open->seq, m_open->commands);
        m_open->used += command->size;
        ++m_open->commands;
        // A thread that waits for work gets this chunk early once it carries enough to be worth a wake-up.
        if (m_open->commands >= kEagerCommands && m_idle.load(std::memory_order_relaxed))
            Flush();
    }
    // A closure run on the recording thread: `f(Context&)`.
    template <class F>
    void Run(F&& f)
    {
        using Fn = std::decay_t<F>;
        struct Cmd final : StreamCommand
        {
            explicit Cmd(F&& fn) : fn(std::forward<F>(fn)) { run = &Exec; }
            static void Exec(Context& c, StreamCommand* self)
            {
                Cmd* cmd = static_cast<Cmd*>(self);
                cmd->fn(c);
                cmd->~Cmd();
            }
            Fn fn;
        };
        static_assert(alignof(Cmd) <= kAlign && sizeof(Cmd) <= kChunkBytes);
        void* at = Reserve(sizeof(Cmd));
        Cmd* cmd = new (at) Cmd(std::forward<F>(f));
        Commit(cmd, sizeof(Cmd));
    }
    // The position of the command committed last.
    u64 LastPosition() const { return m_lastPosition; }
    // Hands the open chunk (and the objects buried until now) to the thread.
    void Flush();
    // Flush, then wait until the thread ran everything: the caller may use the immediate Context directly
    // until it writes again. On the recording thread: nothing.
    void Sync();
    // Waits until the thread ran the chunk with sequence `seq` (it must have been handed over).
    void WaitFor(u64 seq);
    // Waits until every command up to `position` reached a submission (its chunk must have been handed over
    // with a submission after it); false when `timeoutMs` passed first.
    bool WaitSubmitted(u64 position, u32 timeoutMs = ~0u);
    u64 HandedSequence() const { return m_handed; }
    u64 ExecutedSequence() const { return m_executed.load(std::memory_order_acquire); }
    u64 SubmittedThrough() const { return m_submitted.load(std::memory_order_acquire); }

    // ---- frames ----
    // The frame the writer is in (any thread may ask: the deferred contexts tag their memory with it).
    u64 Frame() const { return m_frame.load(std::memory_order_acquire); }
    // The writer handed a frame end over (after its command); keeps it at most one frame ahead.
    void FrameHandedOver();
    // The recording thread ended a frame (Device::EndFrame).
    void NoteFrameDone() { m_framesDone.fetch_add(1, std::memory_order_release); }
    // A long run without a present (loading) ends a frame once frame memory has grown: it is recycled at frame
    // ends only. Asked before the writer allocates, so memory and the command that uses it share a frame.
    void EndFrameIfLong();

    // ---- the recording thread ----
    // The immediate context submitted: every command up to the one running reached the queue.
    void NoteSubmit();

    // ---- any thread ----
    void Bury(void* object, void (*destroy)(void*));

private:
    struct Chunk
    {
        u64 seq = 0;
        u32 used = 0;
        u32 commands = 0;
        std::vector<std::pair<void*, void (*)(void*)>> dead; // destroyed after the chunk's commands
        alignas(64) u8 data[kChunkBytes];
    };
    static constexpr u32 kEagerCommands = 48;
    static constexpr u32 kIdleSubmitWork = 192;   // draws and dispatches worth a submission of an idle thread
    static constexpr u32 kFrameEndChunks = 16;    // chunks without a present before frame memory is checked
    static constexpr u32 kSpinChecks = 4096;      // the thread looks for work this often before it sleeps
    static constexpr size_t kFreeChunks = 64;

    void Rotate();
    void OpenChunk();
    void Loop();
    void Execute(Chunk* chunk);
    Chunk* TakeFree();
    void Progress();
    template <class Pred>
    bool WaitUntil(Pred&& done, u32 timeoutMs = ~0u);

    Device* m_device;
    Context* m_target = nullptr;
    std::thread m_thread;
    std::thread::id m_threadId;
    std::atomic<bool> m_running{false};

    // Writer side.
    Chunk* m_open = nullptr;
    u64 m_handed = 0; // chunks handed over
    u64 m_lastPosition = 0;
    std::atomic<u64> m_frame{0};
    u64 m_framesHanded = 0;
    u32 m_chunksSinceFrame = 0;

    // Shared.
    std::mutex m_lock;
    std::condition_variable m_wake;     // the thread: work or stop
    std::condition_variable m_progress; // waiters: a chunk ran
    std::deque<Chunk*> m_queue;
    std::vector<Chunk*> m_free;
    bool m_stop = false;
    std::atomic<u32> m_queued{0};
    std::atomic<u32> m_waiters{0};
    std::atomic<bool> m_idle{false};
    std::atomic<u64> m_executed{0};
    std::atomic<u64> m_submitted{0};
    std::atomic<u64> m_framesDone{0};

    // Recording thread.
    u64 m_runningSeq = 0;
    u32 m_runningIndex = 0;
    bool m_inChunk = false;

    std::mutex m_graveLock;
    std::vector<std::pair<void*, void (*)(void*)>> m_grave;
};

// The immediate context the engine sees while the recording thread runs: every call becomes a command.
class FrontContext final : public ID3D11DeviceContext
{
public:
    FrontContext(Device* device, Context* target, CommandStream* stream);
    ~FrontContext();

    Context* Target() const { return m_target; }
    CommandStream* Stream() const { return m_stream; }
    // The recording thread finished everything written: the caller may use the target directly.
    Context* Synced()
    {
        m_stream->Sync();
        return m_target;
    }

    // ---- IUnknown, ID3D11DeviceChild ----
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    void STDMETHODCALLTYPE GetDevice(ID3D11Device** device) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT* size, void* data) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void* data) override;
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown* data) override;

    // ---- ID3D11DeviceContext ----
    void STDMETHODCALLTYPE VSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE PSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE PSSetShader(ID3D11PixelShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE PSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE VSSetShader(ID3D11VertexShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE DrawIndexed(UINT indexCount, UINT startIndex, INT baseVertex) override;
    void STDMETHODCALLTYPE Draw(UINT vertexCount, UINT startVertex) override;
    HRESULT STDMETHODCALLTYPE Map(ID3D11Resource* resource, UINT subresource, D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE* mapped) override;
    void STDMETHODCALLTYPE Unmap(ID3D11Resource* resource, UINT subresource) override;
    void STDMETHODCALLTYPE PSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE IASetInputLayout(ID3D11InputLayout* layout) override;
    void STDMETHODCALLTYPE IASetVertexBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers, const UINT* strides, const UINT* offsets) override;
    void STDMETHODCALLTYPE IASetIndexBuffer(ID3D11Buffer* buffer, DXGI_FORMAT format, UINT offset) override;
    void STDMETHODCALLTYPE DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount, UINT startIndex, INT baseVertex, UINT startInstance) override;
    void STDMETHODCALLTYPE DrawInstanced(UINT vertexCountPerInstance, UINT instanceCount, UINT startVertex, UINT startInstance) override;
    void STDMETHODCALLTYPE GSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE GSSetShader(ID3D11GeometryShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY topology) override;
    void STDMETHODCALLTYPE VSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE VSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE Begin(ID3D11Asynchronous* async) override;
    void STDMETHODCALLTYPE End(ID3D11Asynchronous* async) override;
    HRESULT STDMETHODCALLTYPE GetData(ID3D11Asynchronous* async, void* data, UINT size, UINT flags) override;
    void STDMETHODCALLTYPE SetPredication(ID3D11Predicate* predicate, BOOL value) override;
    void STDMETHODCALLTYPE GSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE GSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE OMSetRenderTargets(UINT num, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv) override;
    void STDMETHODCALLTYPE OMSetRenderTargetsAndUnorderedAccessViews(UINT numRTVs, ID3D11RenderTargetView* const* rtvs,
        ID3D11DepthStencilView* dsv, UINT uavStart, UINT numUAVs, ID3D11UnorderedAccessView* const* uavs, const UINT* initialCounts) override;
    void STDMETHODCALLTYPE OMSetBlendState(ID3D11BlendState* state, const FLOAT factor[4], UINT sampleMask) override;
    void STDMETHODCALLTYPE OMSetDepthStencilState(ID3D11DepthStencilState* state, UINT stencilRef) override;
    void STDMETHODCALLTYPE SOSetTargets(UINT num, ID3D11Buffer* const* targets, const UINT* offsets) override;
    void STDMETHODCALLTYPE DrawAuto() override;
    void STDMETHODCALLTYPE DrawIndexedInstancedIndirect(ID3D11Buffer* args, UINT offset) override;
    void STDMETHODCALLTYPE DrawInstancedIndirect(ID3D11Buffer* args, UINT offset) override;
    void STDMETHODCALLTYPE Dispatch(UINT x, UINT y, UINT z) override;
    void STDMETHODCALLTYPE DispatchIndirect(ID3D11Buffer* args, UINT offset) override;
    void STDMETHODCALLTYPE RSSetState(ID3D11RasterizerState* state) override;
    void STDMETHODCALLTYPE RSSetViewports(UINT num, const D3D11_VIEWPORT* viewports) override;
    void STDMETHODCALLTYPE RSSetScissorRects(UINT num, const D3D11_RECT* rects) override;
    void STDMETHODCALLTYPE CopySubresourceRegion(ID3D11Resource* dst, UINT dstSub, UINT x, UINT y, UINT z, ID3D11Resource* src,
        UINT srcSub, const D3D11_BOX* box) override;
    void STDMETHODCALLTYPE CopyResource(ID3D11Resource* dst, ID3D11Resource* src) override;
    void STDMETHODCALLTYPE UpdateSubresource(ID3D11Resource* dst, UINT dstSub, const D3D11_BOX* box, const void* data,
        UINT rowPitch, UINT depthPitch) override;
    void STDMETHODCALLTYPE CopyStructureCount(ID3D11Buffer* dst, UINT offset, ID3D11UnorderedAccessView* src) override;
    void STDMETHODCALLTYPE ClearRenderTargetView(ID3D11RenderTargetView* rtv, const FLOAT color[4]) override;
    void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(ID3D11UnorderedAccessView* uav, const UINT values[4]) override;
    void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(ID3D11UnorderedAccessView* uav, const FLOAT values[4]) override;
    void STDMETHODCALLTYPE ClearDepthStencilView(ID3D11DepthStencilView* dsv, UINT flags, FLOAT depth, UINT8 stencil) override;
    void STDMETHODCALLTYPE GenerateMips(ID3D11ShaderResourceView* srv) override;
    void STDMETHODCALLTYPE SetResourceMinLOD(ID3D11Resource* resource, FLOAT minLod) override;
    FLOAT STDMETHODCALLTYPE GetResourceMinLOD(ID3D11Resource* resource) override;
    void STDMETHODCALLTYPE ResolveSubresource(ID3D11Resource* dst, UINT dstSub, ID3D11Resource* src, UINT srcSub, DXGI_FORMAT format) override;
    void STDMETHODCALLTYPE ExecuteCommandList(ID3D11CommandList* list, BOOL restoreState) override;
    void STDMETHODCALLTYPE HSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE HSSetShader(ID3D11HullShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE HSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE HSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE DSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE DSSetShader(ID3D11DomainShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE DSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE DSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE CSSetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView* const* views) override;
    void STDMETHODCALLTYPE CSSetUnorderedAccessViews(UINT start, UINT num, ID3D11UnorderedAccessView* const* uavs, const UINT* initialCounts) override;
    void STDMETHODCALLTYPE CSSetShader(ID3D11ComputeShader* shader, ID3D11ClassInstance* const* inst, UINT numInst) override;
    void STDMETHODCALLTYPE CSSetSamplers(UINT start, UINT num, ID3D11SamplerState* const* samplers) override;
    void STDMETHODCALLTYPE CSSetConstantBuffers(UINT start, UINT num, ID3D11Buffer* const* buffers) override;
    void STDMETHODCALLTYPE VSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE PSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE PSGetShader(ID3D11PixelShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE PSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE VSGetShader(ID3D11VertexShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE PSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE IAGetInputLayout(ID3D11InputLayout** layout) override;
    void STDMETHODCALLTYPE IAGetVertexBuffers(UINT start, UINT num, ID3D11Buffer** buffers, UINT* strides, UINT* offsets) override;
    void STDMETHODCALLTYPE IAGetIndexBuffer(ID3D11Buffer** buffer, DXGI_FORMAT* format, UINT* offset) override;
    void STDMETHODCALLTYPE GSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE GSGetShader(ID3D11GeometryShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE IAGetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY* topology) override;
    void STDMETHODCALLTYPE VSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE VSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE GetPredication(ID3D11Predicate** predicate, BOOL* value) override;
    void STDMETHODCALLTYPE GSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE GSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE OMGetRenderTargets(UINT num, ID3D11RenderTargetView** rtvs, ID3D11DepthStencilView** dsv) override;
    void STDMETHODCALLTYPE OMGetRenderTargetsAndUnorderedAccessViews(UINT numRTVs, ID3D11RenderTargetView** rtvs,
        ID3D11DepthStencilView** dsv, UINT uavStart, UINT numUAVs, ID3D11UnorderedAccessView** uavs) override;
    void STDMETHODCALLTYPE OMGetBlendState(ID3D11BlendState** state, FLOAT factor[4], UINT* sampleMask) override;
    void STDMETHODCALLTYPE OMGetDepthStencilState(ID3D11DepthStencilState** state, UINT* stencilRef) override;
    void STDMETHODCALLTYPE SOGetTargets(UINT num, ID3D11Buffer** targets) override;
    void STDMETHODCALLTYPE RSGetState(ID3D11RasterizerState** state) override;
    void STDMETHODCALLTYPE RSGetViewports(UINT* num, D3D11_VIEWPORT* viewports) override;
    void STDMETHODCALLTYPE RSGetScissorRects(UINT* num, D3D11_RECT* rects) override;
    void STDMETHODCALLTYPE HSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE HSGetShader(ID3D11HullShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE HSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE HSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE DSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE DSGetShader(ID3D11DomainShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE DSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE DSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE CSGetShaderResources(UINT start, UINT num, ID3D11ShaderResourceView** views) override;
    void STDMETHODCALLTYPE CSGetUnorderedAccessViews(UINT start, UINT num, ID3D11UnorderedAccessView** uavs) override;
    void STDMETHODCALLTYPE CSGetShader(ID3D11ComputeShader** shader, ID3D11ClassInstance** inst, UINT* numInst) override;
    void STDMETHODCALLTYPE CSGetSamplers(UINT start, UINT num, ID3D11SamplerState** samplers) override;
    void STDMETHODCALLTYPE CSGetConstantBuffers(UINT start, UINT num, ID3D11Buffer** buffers) override;
    void STDMETHODCALLTYPE ClearState() override;
    void STDMETHODCALLTYPE Flush() override;
    D3D11_DEVICE_CONTEXT_TYPE STDMETHODCALLTYPE GetType() override { return D3D11_DEVICE_CONTEXT_IMMEDIATE; }
    UINT STDMETHODCALLTYPE GetContextFlags() override { return 0; }
    HRESULT STDMETHODCALLTYPE FinishCommandList(BOOL restoreState, ID3D11CommandList** list) override;

    // ---- writer services of the native API and the swap chain ----
    // Frame memory the recording thread uses in the frame being written.
    UploadAlloc AllocateFrame(VkDeviceSize size, VkDeviceSize alignment)
    {
        // Not while a mapped texture waits for its Unmap: its memory belongs to the frame it was mapped in.
        if (m_textureMaps.empty())
            m_stream->EndFrameIfLong();
        return m_upload.Allocate(size, alignment, m_stream->Frame());
    }
    // Asks the recording thread for a submission after everything written (once per position) and hands it over.
    void RequestSubmit(u64 position);

private:
    class Annotation;
    HRESULT MapStaging(ID3D11Resource* resource, Resource* r, UINT sub, D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE* mapped);
    void NoteStagingWrite(ID3D11Resource* dst);

    Device* m_device;
    Context* m_target;
    CommandStream* m_stream;
    Annotation* m_annotation = nullptr;
    std::atomic<ULONG> m_refs{1};
    UploadAllocator m_upload;
    struct TextureMap
    {
        Resource* resource = nullptr;
        u32 subresource = 0;
        UploadAlloc alloc;
    };
    std::vector<TextureMap> m_textureMaps;
    u64 m_submitAsked = 0; // the position of the last submission asked for
    // ExecuteCommandList: the list's records, taken before the recording thread may run (and empty) the list.
    std::vector<Resource*> m_listReadbacks;
    std::vector<Query*> m_listQueries;
};
} // namespace xrvk
