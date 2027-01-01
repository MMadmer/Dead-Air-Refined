// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The command stream between the writer of the immediate context and the recording thread (vk_stream.h).
#include "vk_layer.h"
#include "xrCore/Platform/Thread.h"

#include <immintrin.h>
#include <new>

namespace gvk::impl
{
CommandStream::~CommandStream()
{
    Stop();
    for (Chunk* chunk : m_free)
        delete chunk;
    m_free.clear();
}

bool CommandStream::Start(Context* target)
{
    if (m_thread.joinable())
        return true;
    m_target = target;
    m_frame.store(m_device->frame.load(std::memory_order_acquire), std::memory_order_release);
    m_stop = false;
    try
    {
        std::lock_guard lock(m_lock);
        m_thread = Threading::OwnThread("xrVulkan recording", [this] { Loop(); });
        // The thread reads nothing of this before it takes the lock for its first chunk.
        m_threadId = m_thread.get_id();
    }
    catch (...)
    {
        return false;
    }
    m_running.store(true, std::memory_order_release);
    return true;
}

void CommandStream::Stop()
{
    if (!m_thread.joinable())
        return;
    Flush();
    {
        std::lock_guard lock(m_lock);
        m_stop = true;
    }
    m_wake.notify_all();
    m_thread.join();
    m_running.store(false, std::memory_order_release);
    m_threadId = {};
    // What was buried after the last chunk (destroying an object may bury more: it is destroyed at once now).
    for (;;)
    {
        std::vector<std::pair<void*, void (*)(void*)>> grave;
        {
            std::lock_guard lock(m_graveLock);
            grave.swap(m_grave);
        }
        if (grave.empty())
            break;
        for (const auto& [object, destroy] : grave)
            destroy(object);
    }
    if (m_open)
    {
        delete m_open;
        m_open = nullptr;
    }
}

CommandStream::Chunk* CommandStream::TakeFree()
{
    {
        std::lock_guard lock(m_lock);
        if (!m_free.empty())
        {
            Chunk* chunk = m_free.back();
            m_free.pop_back();
            return chunk;
        }
    }
    return new Chunk();
}

void CommandStream::OpenChunk()
{
    Chunk* chunk = TakeFree();
    chunk->seq = m_handed + 1;
    chunk->used = 0;
    chunk->commands = 0;
    m_open = chunk;
}

void CommandStream::Rotate()
{
    Flush();
    OpenChunk();
    ++m_chunksSinceFrame;
}

void CommandStream::EndFrameIfLong()
{
    if (m_chunksSinceFrame < kFrameEndChunks || m_device->frameMemory.BytesInUse() <= kEmergencyFrameBytes)
        return;
    std::lock_guard lock(m_device->frameLock);
    if (m_device->frameHolds.load(std::memory_order_acquire))
        return;
    Run([](Context& c) {
        static constexpr char kFormat[] = "~ no Present for a long time: frame memory is recycled at a submission";
        LogOnce(kFormat, kFormat);
        Device* dev = c.device();
        const u64 value = c.Submit();
        dev->stream->NoteFrameSubmitted();
        dev->EndFrame(value, true);
        dev->stream->NoteFrameDone();
    });
    FrameHandedOver();
}

void CommandStream::Flush()
{
    // Nothing is given up before the hand-over succeeded: out of memory leaves the open chunk and the buried
    // objects for the next one.
    bool buried;
    {
        std::lock_guard lock(m_graveLock);
        buried = !m_grave.empty();
    }
    if (!m_open)
    {
        if (!buried)
            return;
        OpenChunk();
    }
    else if (!m_open->commands && !buried)
        return;
    Chunk* chunk = m_open;
    if (buried)
    {
        std::lock_guard lock(m_graveLock);
        chunk->dead.insert(chunk->dead.end(), m_grave.begin(), m_grave.end());
        m_grave.clear();
    }
    bool wake = false;
    {
        std::lock_guard lock(m_lock);
        m_queue.push_back(chunk);
        m_handed = chunk->seq;
        m_queued.fetch_add(1, std::memory_order_release);
        wake = m_idle.load(std::memory_order_relaxed);
    }
    m_open = nullptr;
    if (wake)
        m_wake.notify_one();
}

void CommandStream::Sync()
{
    if (!Running() || OnRecordingThread())
        return;
    Flush();
    WaitFor(m_handed);
}

template <class Pred>
bool CommandStream::WaitUntil(Pred&& done, u32 timeoutMs)
{
    if (done())
        return true;
    const HoldUp wait;
    // The thread usually finishes within microseconds of a hand-over: spin before the kernel wait.
    for (u32 i = 0; i < 2048; ++i)
    {
        _mm_pause();
        if (done())
            return true;
    }
    std::unique_lock lock(m_lock);
    m_waiters.fetch_add(1, std::memory_order_seq_cst);
    bool reached = true;
    if (timeoutMs == ~0u)
        m_progress.wait(lock, [&] { return done(); });
    else
        reached = m_progress.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return done(); });
    m_waiters.fetch_sub(1, std::memory_order_seq_cst);
    return reached;
}

void CommandStream::WaitFor(u64 seq)
{
    if (!Running() || OnRecordingThread())
        return;
    WaitUntil([&] { return m_executed.load(std::memory_order_seq_cst) >= seq; });
}

bool CommandStream::WaitSubmitted(u64 position, u32 timeoutMs)
{
    if (!Running() || OnRecordingThread())
        return true;
    return WaitUntil([&] { return m_submitted.load(std::memory_order_seq_cst) >= position; }, timeoutMs);
}

void CommandStream::FrameHandedOver()
{
    m_frame.store(m_frame.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    m_frameHandedAt[m_framesHanded % kFrameStamps] = Clock::now();
    ++m_framesHanded;
    m_chunksSinceFrame = 0;
    // The writer may not be two frames ahead: the deferred contexts' descriptor pools and the engine's rings of
    // per-frame data count on frames ending in turn.
    if (m_framesHanded - m_framesDone.load(std::memory_order_acquire) > 1)
    {
        Flush();
        WaitUntil([&] { return m_framesHanded - m_framesDone.load(std::memory_order_seq_cst) <= 1; });
    }
}

std::chrono::nanoseconds CommandStream::FrameTail(const std::chrono::nanoseconds drawn) const
{
    if (m_framesHanded < 2)
        return {};
    constexpr Clock::duration none{};
    const u64 frame = (m_framesHanded - 2) % kFrameStamps, before = (frame + kFrameStamps - 1) % kFrameStamps;
    const Clock::time_point handed = m_frameHandedAt[frame];
    const auto kept = (std::max)(m_frameDoneAt[before] - (handed - std::chrono::duration_cast<Clock::duration>(drawn)), none);
    return (std::max)(m_frameSubmittedAt[frame] - kept - handed, none);
}

void CommandStream::NoteSubmit()
{
    m_submitted.store(m_inChunk ? Position(m_runningSeq, m_runningIndex) : Position(m_runningSeq, kChunkEnd),
        std::memory_order_seq_cst);
}

void CommandStream::Bury(void* object, void (*destroy)(void*))
{
    if (!Running())
    {
        destroy(object);
        return;
    }
    try
    {
        std::lock_guard lock(m_graveLock);
        m_grave.emplace_back(object, destroy);
    }
    catch (...)
    {
        // Out of memory: the object leaks rather than going while a command may still name it.
    }
}

void CommandStream::Progress()
{
    if (m_waiters.load(std::memory_order_seq_cst))
    {
        std::lock_guard lock(m_lock);
        m_progress.notify_all();
    }
}

void CommandStream::Loop()
{
    // The thread feeds the GPU.
    Platform::set_thread_priority(Platform::ThreadPriority::above_normal);
    Platform::set_thread_pace(Platform::ThreadPace::fast);
    for (;;)
    {
        // A chunk often follows within microseconds (the writer hands them over as it goes): look before sleeping.
        for (u32 i = 0; i < kSpinChecks && !m_queued.load(std::memory_order_acquire); ++i)
            _mm_pause();
        Chunk* chunk = nullptr;
        {
            std::unique_lock lock(m_lock);
            if (m_queue.empty())
            {
                if (m_stop)
                    break;
                m_idle.store(true, std::memory_order_relaxed);
                m_wake.wait(lock, [&] { return m_stop || !m_queue.empty(); });
                m_idle.store(false, std::memory_order_relaxed);
                if (m_queue.empty())
                    break;
            }
            chunk = m_queue.front();
            m_queue.pop_front();
            m_queued.fetch_sub(1, std::memory_order_relaxed);
        }
        Execute(chunk);
    }
    Progress();
}

void CommandStream::Execute(Chunk* chunk)
{
    const Zone zone("records commands");
    m_runningSeq = chunk->seq;
    m_runningIndex = 0;
    m_inChunk = true;
    u8* at = chunk->data;
    u8* const end = chunk->data + chunk->used;
    while (at < end)
    {
        auto* command = reinterpret_cast<StreamCommand*>(at);
        const u32 size = command->size;
        // An exception must not end this thread: the engine would wait for it for ever.
        try
        {
            command->run(*m_target, command);
        }
        catch (const std::bad_alloc&)
        {
            static constexpr char kFormat[] = "! out of memory in a recorded command, the command was dropped";
            LogOnce(kFormat, kFormat);
        }
        at += size;
        ++m_runningIndex;
    }
    m_inChunk = false;
    Context& c = *m_target;
    c.FlushRetired();
    // Work recorded while the writer is busy elsewhere reaches the GPU now rather than at the next present.
    if (!m_queued.load(std::memory_order_acquire) && c.workSinceSubmit >= kIdleSubmitWork)
        c.Submit();
    else if (!c.Unsubmitted())
        m_submitted.store(Position(chunk->seq, kChunkEnd), std::memory_order_seq_cst);
    for (const auto& [object, destroy] : chunk->dead)
        destroy(object);
    chunk->dead.clear();
    m_executed.store(chunk->seq, std::memory_order_seq_cst);
    {
        std::lock_guard lock(m_lock);
        if (m_free.size() < kFreeChunks)
        {
            m_free.push_back(chunk);
            chunk = nullptr;
        }
    }
    delete chunk;
    Progress();
}
} // namespace gvk::impl
