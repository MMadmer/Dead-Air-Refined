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

#include "xrCore/Threading/OwnThread.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>

namespace gvk::impl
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
    // How much longer than the writer, which drew it for so long, the recording thread would have been at the newest frame
    // both are done with, up to the frame's last submission, had the last frame's present not kept it: there it waits for
    // the card and for the display. The writer's thread only.
    std::chrono::nanoseconds FrameTail(std::chrono::nanoseconds drawn) const;
    // The recording thread submitted the last work of a frame; what it waits for the display follows.
    void NoteFrameSubmitted() { m_frameSubmittedAt[m_framesDone.load(std::memory_order_relaxed) % kFrameStamps] = Clock::now(); }
    // The recording thread ended a frame (Device::EndFrame).
    void NoteFrameDone()
    {
        m_frameDoneAt[m_framesDone.load(std::memory_order_relaxed) % kFrameStamps] = Clock::now();
        m_framesDone.fetch_add(1, std::memory_order_release);
    }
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
    using Clock = std::chrono::steady_clock;
    static constexpr u32 kFrameStamps = 4;        // more than the frames between the two threads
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
    Threading::OwnThread m_thread;
    std::thread::id m_threadId;
    std::atomic<bool> m_running{false};

    // Writer side.
    Chunk* m_open = nullptr;
    u64 m_handed = 0; // chunks handed over
    u64 m_lastPosition = 0;
    std::atomic<u64> m_frame{0};
    u64 m_framesHanded = 0;
    Clock::time_point m_frameHandedAt[kFrameStamps]{};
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
    Clock::time_point m_frameSubmittedAt[kFrameStamps]{}, m_frameDoneAt[kFrameStamps]{}; // read by the writer once the frame is done
    u64 m_runningSeq = 0;
    u32 m_runningIndex = 0;
    bool m_inChunk = false;

    std::mutex m_graveLock;
    std::vector<std::pair<void*, void (*)(void*)>> m_grave;
};

// The immediate context the engine sees while the recording thread runs: every call becomes a command.
class FrontContext final : public gvk::Context
{
public:
    // The core's context, not the interface this class implements.
    using Context = impl::Context;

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

    // ---- gvk::Object, gvk::DeviceChild ----
    u32 AddRef() override;
    u32 Release() override;
    void SetDebugName(const char*) override {}
    gvk::UserDefinedAnnotation* Annotation() override;

    // ---- gvk::Context ----
    u64 Frame() override;
    bool WriteConstants(const void* data, u32 bytes, gvk::Constants& constants) override;
    void SetConstants(const gvk::ConstantBinding* bindings, u32 count) override;
    void SetShaderResources(gvk::Stage stage, u32 start, u32 num, gvk::ShaderResourceView* const* views) override;
    void SetSamplers(gvk::Stage stage, u32 start, u32 num, gvk::SamplerState* const* samplers) override;
    void SetProgram(gvk::Program* program) override;
    void DrawIndexed(u32 indexCount, u32 startIndex, int baseVertex) override;
    void Draw(u32 vertexCount, u32 startVertex) override;
    gvk::Result Map(gvk::Resource* resource, u32 subresource, gvk::Map type, u32 flags, gvk::MappedSubresource* mapped) override;
    void Unmap(gvk::Resource* resource, u32 subresource) override;
    void IASetInputLayout(gvk::InputLayout* layout) override;
    void IASetVertexBuffers(u32 start, u32 num, gvk::Buffer* const* buffers, const u32* strides, const u32* offsets) override;
    void IASetIndexBuffer(gvk::Buffer* buffer, gvk::Format format, u32 offset) override;
    void DrawIndexedInstanced(u32 indexCountPerInstance, u32 instanceCount, u32 startIndex, int baseVertex, u32 startInstance) override;
    void IASetPrimitiveTopology(gvk::PrimitiveTopology topology) override;
    void Begin(gvk::Asynchronous* async) override;
    void End(gvk::Asynchronous* async) override;
    gvk::Result GetData(gvk::Asynchronous* async, void* data, u32 size, u32 flags) override;
    void BeginPass(const gvk::PassDesc& desc) override;
    void EndPass() override;
    void OMSetBlendState(gvk::BlendState* state, const float factor[4], u32 sampleMask) override;
    void OMSetDepthStencilState(gvk::DepthStencilState* state, u32 stencilRef) override;
    void Dispatch(u32 x, u32 y, u32 z) override;
    void DispatchIndirect(gvk::Buffer* args, u32 offset) override;
    void RSSetState(gvk::RasterizerState* state) override;
    void RSSetViewports(u32 num, const gvk::Viewport* viewports) override;
    void RSSetScissorRects(u32 num, const gvk::Rect* rects) override;
    void CopySubresourceRegion(gvk::Resource* dst, u32 dstSub, u32 x, u32 y, u32 z, gvk::Resource* src,
        u32 srcSub, const gvk::Box* box) override;
    void CopyResource(gvk::Resource* dst, gvk::Resource* src) override;
    void GenerateMips(gvk::Resource* resource) override;
    void UpdateSubresource(gvk::Resource* dst, u32 dstSub, const gvk::Box* box, const void* data,
        u32 rowPitch, u32 depthPitch) override;
    void ClearView(gvk::RenderTargetView* rtv, const float color[4]) override;
    void ClearUnorderedAccessViewUint(gvk::UnorderedAccessView* uav, const u32 values[4]) override;
    void ClearUnorderedAccessViewFloat(gvk::UnorderedAccessView* uav, const float values[4]) override;
    void ClearView(gvk::DepthStencilView* dsv, u32 flags, float depth, u8 stencil) override;
    void ExecuteCommandList(gvk::CommandList* list, BOOL restoreState) override;
    void CSSetUnorderedAccessViews(u32 start, u32 num, gvk::UnorderedAccessView* const* uavs, const u32* initialCounts) override;
    void CSSetShader(gvk::ComputeShader* shader) override;
    void ClearState() override;
    void Flush() override;
    gvk::DeviceContextType GetType() override { return gvk::DEVICE_CONTEXT_IMMEDIATE; }
    gvk::Result FinishCommandList(BOOL restoreState, gvk::CommandList** list) override;

    // ---- writer services of the native API and the swap chain ----
    // Frame memory the recording thread uses in the frame being written.
    UploadAlloc AllocateFrame(VkDeviceSize size, VkDeviceSize alignment) { return m_upload.Allocate(size, alignment, Frame()); }
    // Asks the recording thread for a submission after everything written (once per position) and hands it over.
    void RequestSubmit(u64 position);

private:
    class Labels;
    gvk::Result MapStaging(gvk::Resource* resource, Resource* r, u32 sub, gvk::Map type, u32 flags, gvk::MappedSubresource* mapped);
    void NoteStagingWrite(gvk::Resource* dst);

    Device* m_device;
    Context* m_target;
    CommandStream* m_stream;
    Labels* m_annotation = nullptr;
    std::atomic<u32> m_refs{1};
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
} // namespace gvk::impl
