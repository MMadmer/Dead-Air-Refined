// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "TaskManager.hpp"
#include "Lock.hpp"
#include "ScopeLock.hpp"
#include "ThreadUtil.h"
#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Hitches.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Prof.h"

#include <SDL3/SDL_events.h>
#include <immintrin.h>

#include <condition_variable>
#include <mutex>

xr_unique_ptr<TaskManager> TaskScheduler;

namespace
{
constexpr u32 CAPACITY = 1024;
constexpr u32 MASK = CAPACITY - 1;

// Threads asleep in a wait: a finished task makes a system call only when there is one.
std::atomic<u32> s_waiting{};

// Looks at the queues, with longer and longer pauses between them, before a waiting thread goes to sleep: about 30
// microseconds, what a sleep and a waking cost together.
constexpr u32 IDLE_LOOKS = 24;
} // namespace

// The deque is Chase and Lev's with the memory orders of Le, Pop, Cohen and Zappa Nardelli (PPoPP 2013), of a fixed
// size: a push that finds it full says so, and the caller runs the task itself. A task may have been taken by its handle
// while it lies here: who meets it claims it first, and passes it by if that fails.
struct alignas(64) TaskManager::Worker
{
    alignas(64) std::atomic<s64> top{};
    alignas(64) std::atomic<s64> bottom{};
    std::atomic<size_t> executed{};
    size_t allocated{};
    u32 random{};
    Lock outside; // the deque of the threads that are no workers has many owners, one at a time
    alignas(64) std::atomic<Task*> tasks[CAPACITY]{};
    Task storage[CAPACITY];

    // Null: every slot holds a task that has not finished.
    Task* allocate() noexcept
    {
        for (u32 i = 0; i < CAPACITY; ++i)
        {
            Task& task = storage[allocated++ & MASK];
            const u32 life = task.life.load(std::memory_order_acquire);
            if (life % Task::PHASES != Task::Free)
                continue;
            task.life.store(life + Task::Made, std::memory_order_relaxed);
            return &task;
        }
        return nullptr;
    }

    bool push(Task& task) noexcept
    {
        const s64 b = bottom.load(std::memory_order_relaxed);
        if (b - top.load(std::memory_order_acquire) >= s64(CAPACITY))
            return false;
        tasks[b & MASK].store(&task, std::memory_order_relaxed);
        bottom.store(b + 1, std::memory_order_release);
        return true;
    }

    Task* pop() noexcept
    {
        const s64 b = bottom.load(std::memory_order_relaxed) - 1;
        if (b < top.load(std::memory_order_relaxed))
            return nullptr;
        bottom.store(b, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        s64 t = top.load(std::memory_order_relaxed);
        Task* task = t <= b ? tasks[b & MASK].load(std::memory_order_relaxed) : nullptr;
        if (t >= b)
        {
            // The last one: a thief may be at it too.
            if (task && !top.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst, std::memory_order_relaxed))
                task = nullptr;
            bottom.store(b + 1, std::memory_order_relaxed);
        }
        return task;
    }

    Task* steal() noexcept
    {
        for (;;)
        {
            s64 t = top.load(std::memory_order_acquire);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            if (t >= bottom.load(std::memory_order_acquire))
                return nullptr;
            Task* task = tasks[t & MASK].load(std::memory_order_relaxed);
            if (top.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst, std::memory_order_relaxed))
                return task;
        }
    }

    // Any thread: claims the oldest task that matches, wherever it lies. It stays in the deque until somebody meets it.
    template <typename Match>
    Task* pick(const Match& match) const noexcept
    {
        for (s64 i = top.load(std::memory_order_acquire); i < bottom.load(std::memory_order_acquire); ++i)
        {
            if (Task* task = tasks[i & MASK].load(std::memory_order_relaxed); task->Claim(match))
                return task;
        }
        return nullptr;
    }

    // The owner: claims the newest task that matches of those pushed since the bottom was at `from`. What lies above it
    // and is somebody else's stays.
    template <typename Match>
    Task* take(const s64 from, const Match& match) noexcept
    {
        s64 i;
        while ((i = bottom.load(std::memory_order_relaxed) - 1) >= std::max(from, top.load(std::memory_order_acquire)))
        {
            Task& newest = *tasks[i & MASK].load(std::memory_order_relaxed);
            const u32 life = newest.life.load(std::memory_order_acquire);
            if (life % Task::PHASES == Task::Queued && !match(newest, life / Task::PHASES))
                break;
            if (Task* task = pop(); task && task->Claim())
                return task;
        }
        while (--i >= std::max(from, top.load(std::memory_order_acquire)))
        {
            if (Task* task = tasks[i & MASK].load(std::memory_order_relaxed); task->Claim(match))
                return task;
        }
        return nullptr;
    }

    s64 size() const noexcept { return bottom.load(std::memory_order_relaxed) - top.load(std::memory_order_relaxed); }

    u32 next_random() noexcept
    {
        random = random * 0x9e3779b1u + 0xba5703f5u;
        return random >> 16;
    }
};

struct TaskManager::Loop
{
    std::atomic<size_t> next{};
    const size_t count;
    const void* const context;
    void (*const run)(const void*, size_t);

    template <typename Enough>
    void Work(const Enough& enough)
    {
        for (size_t i; !enough() && (i = next.fetch_add(1, std::memory_order_relaxed)) < count;)
            run(context, i);
    }
    void Work()
    {
        Work([] { return false; });
    }
};

// The pool of the jobs and what its threads pick from. A job that was taken by its handle leaves the queue when its
// turn comes.
struct TaskManager::Background
{
    static constexpr u32 BLOCK = 256; // slots made at once
    static constexpr u32 MOST_BLOCKS = 256;

    // A loop of a job at work, open to the threads that have nothing before it.
    struct OpenLoop
    {
        Loop& loop;
        const pcstr name;
        const JobPriority priority;
        size_t wanted;
        size_t helping{};
    };
    struct Piece
    {
        Task* task{};
        OpenLoop* loop{};
        JobPriority priority{};
    };

    std::mutex lock;
    std::condition_variable work, helper_left;
    xr_deque<TaskHandle> queues[JOB_PRIORITIES];
    xr_vector<OpenLoop*> loops;
    bool stopping{};
    bool stopped{}; // no thread is left

    // Threads at jobs that are not of the highest priority, and how many of them may be: never all, or a job somebody
    // waits for would wait itself. Those at jobs of the lowest are one less, or what is in no hurry and takes long would
    // hold up all the rest.
    std::atomic<size_t> busy{};
    std::atomic<size_t> busy_low{};
    std::atomic<size_t> limit{};
    std::atomic<bool> in_play{};

    u32 first_slot{};
    u32 made{};
    std::atomic<Task*> blocks[MOST_BLOCKS]{};
    xr_vector<u32> free;

    size_t count{};
    std::unique_ptr<Threading::OwnThread[]> threads;

    ~Background()
    {
        for (std::atomic<Task*>& block : blocks)
            delete[] block.load(std::memory_order_relaxed);
    }

    Task& at(const u32 place) const noexcept
    {
        return blocks[place / BLOCK].load(std::memory_order_acquire)[place % BLOCK];
    }

    // The lock is held.
    void occupy(const JobPriority priority) noexcept
    {
        busy.fetch_add(priority != JobPriority::High, std::memory_order_relaxed);
        busy_low.fetch_add(priority == JobPriority::Low, std::memory_order_relaxed);
    }
    void vacate(const JobPriority priority) noexcept
    {
        busy.fetch_sub(priority != JobPriority::High, std::memory_order_relaxed);
        busy_low.fetch_sub(priority == JobPriority::Low, std::memory_order_relaxed);
    }
    // Whether so many more threads have places at jobs of the priority. With the lock held it holds until they take them.
    bool fit(const JobPriority priority, const size_t more) const noexcept
    {
        const size_t most = limit.load(std::memory_order_relaxed);
        return priority == JobPriority::High ||
            (busy.load(std::memory_order_relaxed) + more <= most &&
                (priority != JobPriority::Low || busy_low.load(std::memory_order_relaxed) + more < most));
    }

    // The lock is held. A helper may leave before the end, when others need its thread more: somebody else may come.
    void leave(OpenLoop& open) noexcept
    {
        ++open.wanted;
        if (!--open.helping)
            helper_left.notify_all();
    }

    // The lock is held.
    Piece pick() noexcept
    {
        for (size_t level = 0; level < JOB_PRIORITIES; ++level)
        {
            const auto priority = JobPriority(level);
            if (!fit(priority, 1))
                break;
            for (OpenLoop* open : loops)
            {
                if (open->priority != priority || !open->wanted ||
                    open->loop.next.load(std::memory_order_relaxed) >= open->loop.count)
                    continue;
                --open->wanted;
                ++open->helping;
                return { nullptr, open, priority };
            }
            if (Task* task = take(priority))
                return { task, nullptr, priority };
        }
        return {};
    }

    // The lock is held. The first job of a priority that nobody has begun.
    Task* take(const JobPriority priority) noexcept
    {
        for (xr_deque<TaskHandle>& queue = queues[size_t(priority)]; !queue.empty();)
        {
            const TaskHandle first = queue.front();
            queue.pop_front();
            if (Task& task = at(first.slot - first_slot); task.Claim(first))
                return &task;
        }
        return nullptr;
    }
};

struct TaskManager::Thread
{
    Worker* worker{};        // of the lane of the frame
    size_t id{ size_t(-1) };
    const Task* running{};
    bool background{};
    JobPriority priority{ JobPriority::Normal }; // of what a thread of the background does
    int pace{ -1 };
};

constinit thread_local TaskManager::Thread TaskManager::s_thread;

TaskManager::TaskManager()
    : m_count(std::clamp(Platform::processors().threads, 1u, 64u)),
      m_cores_differ(Platform::processors().fast_cores < Platform::processors().cores),
      m_workers(std::make_unique<Worker[]>(m_count + 1)), m_threads(std::make_unique<Threading::OwnThread[]>(m_count)),
      m_background(std::make_unique<Background>())
{
    u32 slot = 0;
    for (size_t i = 0; i <= m_count; ++i)
    {
        m_workers[i].random = u32(i + 1) * 0xba5703f5u;
        for (Task& task : m_workers[i].storage)
            task.slot = slot++;
    }
    m_background->first_slot = slot;

    s_thread.worker = &m_workers[0];
    s_thread.id = 0;
    Platform::set_thread_pace(Platform::ThreadPace::fast);
    // Every other thread is spare work for the slower cores; this one is what the frame takes as long as.
    if (m_cores_differ)
        Platform::set_thread_priority(Platform::ThreadPriority::above_normal);

    for (size_t i = 1; i < m_count; ++i)
        m_threads[i] = Threading::RunThread("Frame worker", &TaskManager::WorkerLoop, this, i);

    // Three at the least: a job that waits for a file or for another one leaves a thread to the rest.
    Background& background = *m_background;
    background.count = std::max<size_t>(m_count - 1, 3);
    background.limit = background.count - 1;
    background.threads = std::make_unique<Threading::OwnThread[]>(background.count);
    for (size_t i = 0; i < background.count; ++i)
        background.threads[i] = Threading::RunThread("Background", &TaskManager::BackgroundLoop, this, m_count + i);
}

TaskManager::~TaskManager() { Stop(); }

void TaskManager::Stop()
{
    Background& background = *m_background;
    if (background.stopped)
        return;

    xr_deque<TaskHandle> dropped;
    {
        std::lock_guard lock(background.lock);
        background.stopping = true;
        background.limit = background.count;
        dropped.swap(background.queues[size_t(JobPriority::Low)]);
    }
    background.work.notify_all();
    for (const TaskHandle handle : dropped)
        Drop(At(handle.slot), handle);
    for (size_t i = 0; i < background.count; ++i)
        background.threads[i].join();
    for (;;)
    {
        // What another thread added as the last of these ended.
        Background::Piece late;
        {
            std::lock_guard lock(background.lock);
            background.stopped = true;
            late = background.pick();
        }
        if (late.task)
            RunTask(*late.task);
        else if (late.loop)
        {
            late.loop->loop.Work();
            std::lock_guard lock(background.lock);
            background.leave(*late.loop);
        }
        else
            break;
    }

    while (Task* task = FindTask())
        RunTask(*task);
    m_stop.store(true, std::memory_order_seq_cst);
    m_news.fetch_add(1, std::memory_order_seq_cst);
    Platform::wake_all(m_news);
    for (size_t i = 1; i < m_count; ++i)
        m_threads[i].join();
    s_thread = {};
}

size_t TaskManager::GetCurrentWorkerID() noexcept { return s_thread.id; }
size_t TaskManager::GetThreadsCount() const noexcept { return m_count + m_background->count; }

size_t TaskManager::GetExecutedCount() const noexcept
{
    size_t executed = 0;
    for (size_t i = 0; i <= m_count; ++i)
        executed += m_workers[i].executed.load(std::memory_order_relaxed);
    return executed;
}

// Slots.

TaskManager::Task& TaskManager::At(const u32 slot) const noexcept
{
    const u32 first = m_background->first_slot;
    return slot < first ? m_workers[slot / CAPACITY].storage[slot % CAPACITY] : m_background->at(slot - first);
}

bool TaskManager::OfBackground(const Task& task) const noexcept { return task.slot >= m_background->first_slot; }

TaskManager::Task& TaskManager::TakeSlot()
{
    for (;;)
    {
        if (Worker* const own = s_thread.worker)
        {
            if (Task* task = own->allocate())
                return *task;
        }
        else
        {
            Worker& others = m_workers[m_count];
            ScopeLock lock(&others.outside);
            if (Task* task = others.allocate())
                return *task;
        }
        // None is free: whatever is there to be done makes one so.
        if (Task* task = FindTask())
            RunTask(*task);
        else
            Platform::yield();
    }
}

TaskManager::Task& TaskManager::TakeJobSlot()
{
    Background& background = *m_background;
    std::unique_lock lock(background.lock);
    while (background.free.empty() && background.made == Background::MOST_BLOCKS)
    {
        // There are as many as there can be: who adds one does one.
        Task* first = nullptr;
        for (size_t level = 0; level < JOB_PRIORITIES && !first; ++level)
            first = background.take(JobPriority(level));
        lock.unlock();
        if (first)
            RunTask(*first);
        else
            Platform::yield();
        lock.lock();
    }
    if (background.free.empty())
    {
        Task* const block = new Task[Background::BLOCK];
        const u32 first = background.first_slot + background.made * Background::BLOCK;
        for (u32 i = Background::BLOCK; i--;)
        {
            block[i].slot = first + i;
            background.free.push_back(first + i);
        }
        background.blocks[background.made++].store(block, std::memory_order_release);
    }
    Task& task = At(background.free.back());
    background.free.pop_back();
    task.life.store(task.life.load(std::memory_order_relaxed) + Task::Made, std::memory_order_relaxed);
    return task;
}

// The life of a task.

void TaskManager::Prepare(Task& task, const pcstr name, const JobPriority priority, Task* const parent) noexcept
{
    task.name = name;
    task.priority = priority;
    task.jobs.store(1, std::memory_order_relaxed);
    task.waits.store(1, std::memory_order_relaxed);
    task.group.store(parent ? parent->group.load(std::memory_order_relaxed) : task.slot, std::memory_order_relaxed);
    task.parent.store(parent ? parent->slot : NONE, std::memory_order_relaxed);
    task.successors.store(u64(task.Handle().generation) << 32 | NONE, std::memory_order_relaxed);
    if (parent)
        parent->jobs.fetch_add(1, std::memory_order_relaxed);
}

TaskHandle TaskManager::Begin(Task& task, const pcstr name, const JobPriority priority, const TaskHandle parent,
    const After& after, const bool of_service)
{
    VERIFY2(!parent || !IsFinished(parent), "A part is given to a task that has finished");
    Prepare(task, name, priority, parent ? &At(parent.slot) : nullptr);
    task.of_service = of_service;
    const TaskHandle handle = task.Handle();
    for (u32 i = 0; i < After::MOST; ++i)
    {
        task.after[i].store(after.tasks[i], std::memory_order_relaxed);
        if (after.tasks[i])
            Follow(task, i, after.tasks[i]);
    }
    Met(task);
    return handle;
}

// Puts the task among the successors of `first`, as the one that has it for its after[index]. A finished one has none:
// its list is closed, or that of a later generation.
void TaskManager::Follow(Task& task, const u32 index, const TaskHandle first) noexcept
{
    std::atomic<u64>& successors = At(first.slot).successors;
    task.waits.fetch_add(1, std::memory_order_relaxed);
    const u64 self = u64(first.generation) << 32 | (task.slot * After::MOST + index);
    u64 seen = successors.load(std::memory_order_acquire);
    while (u32(seen >> 32) == first.generation && u32(seen) != CLOSED)
    {
        task.next[index] = u32(seen);
        if (successors.compare_exchange_weak(seen, self, std::memory_order_acq_rel, std::memory_order_acquire))
            return;
    }
    task.waits.fetch_sub(1, std::memory_order_relaxed);
}

// One of the things a task waits for is there. With the last of them it goes to the threads of its lane.
void TaskManager::Met(Task& task)
{
    if (task.waits.fetch_sub(1, std::memory_order_acq_rel) != 1)
        return;
    if (!OfBackground(task))
    {
        if (!Push(task))
        {
            if (task.Claim())
                RunTask(task);
            return;
        }
        // Dekker's pair of the worker's announcement in WorkerLoop.
        std::atomic_thread_fence(std::memory_order_seq_cst);
        Wake(1);
        return;
    }

    const TaskHandle handle = task.Handle();
    task.life.fetch_add(1, std::memory_order_release);
    Background& background = *m_background;
    bool dropped, stopped;
    {
        std::lock_guard lock(background.lock);
        stopped = background.stopped;
        dropped = (background.stopping && task.priority == JobPriority::Low) || (stopped && task.of_service);
        if (!dropped && !stopped)
            background.queues[size_t(task.priority)].push_back(handle);
    }
    if (dropped)
        Drop(task, handle);
    else if (!stopped)
        background.work.notify_one();
    else if (task.Claim(handle))
        RunTask(task);
}

// A job that will not be done: it is finished without having run.
void TaskManager::Drop(Task& task, const TaskHandle handle)
{
    if (!task.Claim(handle))
        return;
    task.call(task, false);
    Finish(task);
}

bool TaskManager::Push(Task& task) noexcept
{
    task.life.fetch_add(1, std::memory_order_release); // it is queued from here on
    if (s_thread.worker)
        return s_thread.worker->push(task);
    if (m_stop.load(std::memory_order_relaxed))
        return false;
    Worker& others = m_workers[m_count];
    ScopeLock lock(&others.outside);
    return others.push(task);
}

// The task has been claimed.
void TaskManager::Call(Task& task)
{
    const Prof::Zone zone(task.name);
    const Task* const outer = std::exchange(s_thread.running, &task);
    task.call(task, true);
    s_thread.running = outer;
    if (Worker* const own = s_thread.worker)
        own->executed.store(own->executed.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

// The callable is gone. The task is finished if its parts are, and then so may be the one it is a part of.
void TaskManager::Finish(Task& task)
{
    for (Task* it = &task; it;)
    {
        if (it->jobs.fetch_sub(1, std::memory_order_acq_rel) != 1)
            return;
        const u32 parent = it->parent.load(std::memory_order_relaxed);
        const u32 generation = it->life.load(std::memory_order_relaxed) / Task::PHASES;
        const bool background = OfBackground(*it);
        const u32 slot = it->slot;
        u32 next = u32(it->successors.exchange(u64(generation) << 32 | CLOSED, std::memory_order_acq_rel));

        // From here on the slot may hold another task. No handle has the generation 0.
        const u32 life = (generation + 1) * Task::PHASES;
        it->life.store(life ? life : Task::PHASES, std::memory_order_seq_cst);
        if (s_waiting.load(std::memory_order_seq_cst))
            Platform::wake_all(it->life);
        if (background)
        {
            std::lock_guard lock(m_background->lock);
            m_background->free.push_back(slot);
        }

        while (next != NONE)
        {
            Task& successor = At(next / After::MOST);
            next = successor.next[next % After::MOST];
            Met(successor);
        }
        it = parent == NONE ? nullptr : &At(parent);
    }
}

// The lane of the frame.

void TaskManager::Wake(const u32 count) noexcept
{
    const u32 sleeping = m_sleeping.load(std::memory_order_seq_cst);
    if (!sleeping)
        return;
    m_news.fetch_add(1, std::memory_order_seq_cst);
    for (u32 i = std::min(count, sleeping); i; --i)
        Platform::wake_one(m_news);
}

TaskManager::Task* TaskManager::Steal() noexcept
{
    const auto from = [this](Worker& victim) -> Task* {
        while (victim.size() > 0)
        {
            Task* const task = victim.steal();
            if (!task)
                return nullptr;
            if (!task->Claim())
                continue;
            // Whoever comes for work and sees more of it brings two along: a burst of tasks wakes the workers as a
            // tree, not one by one from the thread that pushed them.
            if (const s64 left = victim.size(); left > 0)
                Wake(u32(std::min<s64>(left, 2)));
            return task;
        }
        return nullptr;
    };

    // Most of a frame's work begins on the primary thread.
    Worker* const own = s_thread.worker;
    if (own != &m_workers[0])
    {
        if (Task* task = from(m_workers[0]))
            return task;
    }

    const size_t queues = m_count + 1;
    size_t index = (own ? own->next_random() : 0u) % queues;
    for (size_t i = 0; i < queues; ++i, index = index + 1 == queues ? 0 : index + 1)
    {
        if (&m_workers[index] == own || index == 0)
            continue;
        if (Task* task = from(m_workers[index]))
            return task;
    }
    return nullptr;
}

TaskManager::Task* TaskManager::FindTask() noexcept
{
    if (Worker* const own = s_thread.worker)
    {
        while (Task* task = own->pop())
        {
            if (task->Claim())
                return task;
        }
    }
    return Steal();
}

// A part of one task, wherever it lies.
TaskManager::Task* TaskManager::FindOf(const u32 group) noexcept
{
    const auto match = [group](const Task& task, u32) {
        return task.group.load(std::memory_order_relaxed) == group;
    };
    Worker* const own = s_thread.worker;
    if (own)
    {
        if (Task* task = own->take(0, match))
            return task;
    }
    for (size_t i = 0; i <= m_count; ++i)
    {
        if (&m_workers[i] == own)
            continue;
        if (Task* task = m_workers[i].pick(match))
            return task;
    }
    return nullptr;
}

void TaskManager::WorkerLoop(const size_t id)
{
    s_thread.worker = &m_workers[id];
    s_thread.id = id;
    Platform::set_thread_pace(Platform::ThreadPace::fast);
    while (!m_stop.load(std::memory_order_acquire))
    {
        if (Task* task = FindTask())
        {
            RunTask(*task);
            continue;
        }

        // Announced before the last look at the queues: whoever adds a task reads the count after pushing it, so one of
        // the two always sees the other and no task waits for a worker that went to sleep past it.
        const u32 seen = m_news.load(std::memory_order_seq_cst);
        m_sleeping.fetch_add(1, std::memory_order_seq_cst);
        Task* task = FindTask();
        if (!task && !m_stop.load(std::memory_order_seq_cst))
            Platform::wait(m_news, seen);
        m_sleeping.fetch_sub(1, std::memory_order_relaxed);
        if (task)
            RunTask(*task);
    }
}

// Waits.

bool TaskManager::IsFinished(const TaskHandle handle) const noexcept
{
    return !handle || At(handle.slot).life.load(std::memory_order_acquire) / Task::PHASES != handle.generation;
}

// Nothing to do until the task is finished, or for the time at most: a failure's window may want the messages of this
// thread, or a part of the task may have been added that it can take.
void TaskManager::Rest(const TaskHandle handle, u32& idle, const u32 milliseconds) const
{
    if (s_thread.id == 0 && xrDebug::ProcessingFailure())
        SDL_PumpEvents(); // the failure's window of another thread needs this one's messages

    if (idle < IDLE_LOOKS)
    {
        for (u32 i = 0; i < 1u << std::min(idle / 2, 6u); ++i)
            _mm_pause();
        ++idle;
        return;
    }

    const std::atomic<u32>& life = At(handle.slot).life;
    s_waiting.fetch_add(1, std::memory_order_seq_cst);
    const u32 seen = life.load(std::memory_order_seq_cst);
    if (seen / Task::PHASES == handle.generation)
        Platform::wait(life, seen, milliseconds);
    s_waiting.fetch_sub(1, std::memory_order_relaxed);
}

void TaskManager::Wait(const TaskHandle handle)
{
    if (IsFinished(handle))
        return;
    VERIFY2(!OfBackground(At(handle.slot)) || !s_thread.running || OfBackground(*s_thread.running),
        "A task of the frame waits for a job of the background");

    const Hitches::Wait wait(Hitches::For::Tasks);
    // What it begins after comes first: nobody else may be there to run it.
    while (TaskHandle first = Before(handle))
    {
        while (const TaskHandle earlier = Before(first))
            first = earlier;
        Join(first);
    }
    Join(handle);
}

// What the task begins after and has not finished, or nothing. While the task is not finished, what is read of it is its
// own.
TaskHandle TaskManager::Before(const TaskHandle handle) const noexcept
{
    for (const std::atomic<TaskHandle>& after : At(handle.slot).after)
    {
        const TaskHandle first = after.load(std::memory_order_acquire);
        if (IsFinished(handle))
            return {};
        if (!IsFinished(first))
            return first;
    }
    return {};
}

void TaskManager::Join(const TaskHandle handle)
{
    Task& task = At(handle.slot);
    const bool background = OfBackground(task);
    const u32 group = task.group.load(std::memory_order_acquire);

    u32 idle = 0;
    while (!IsFinished(handle))
    {
        Task* const next = task.Claim(handle) ? &task : background ? nullptr : FindOf(group);
        if (next)
        {
            RunTask(*next);
            idle = 0;
        }
        else
            Rest(handle, idle, background ? 16 : 1);
    }
}

// Loops.

// The loops of a job are the background's: on its threads, and on one outside the scheduler that waits for the job and
// does it itself. A worker or the primary thread that does so has the frame's at its hand.
bool TaskManager::AtJob() const noexcept
{
    return s_thread.background || (!s_thread.worker && s_thread.running && OfBackground(*s_thread.running));
}

void TaskManager::RunIndices(
    const pcstr name, const size_t count, const void* context, void (*const run)(const void*, size_t))
{
    if (!count)
        return;
    const Prof::Zone zone(name);
    Loop loop{ {}, count, context, run };
    const bool at_job = AtJob();
    const size_t helpers = std::min(count, at_job ? m_background->count : m_count) - 1;
    if (!helpers)
        loop.Work();
    else if (at_job)
        RunInBackground(name, loop, helpers);
    else
        RunInFrame(name, loop, helpers);
}

void TaskManager::RunInFrame(const pcstr name, Loop& loop, const size_t helpers)
{
    // The helpers are parts of a task nobody runs, and of the group of what this thread is at: who waits for that may
    // help here as well.
    Task& whole = TakeSlot();
    Prepare(whole, name, JobPriority::Normal, nullptr);
    if (s_thread.running)
        whole.group.store(s_thread.running->group.load(std::memory_order_relaxed), std::memory_order_relaxed);
    const TaskHandle all = whole.Handle();

    Worker* const own = s_thread.worker;
    Worker& queue = own ? *own : m_workers[m_count];
    const s64 mark = own ? own->bottom.load(std::memory_order_relaxed) : 0;
    for (size_t i = 0; i < helpers; ++i)
    {
        Task& helper = Fill(TakeSlot(), [&loop] { loop.Work(); });
        Prepare(helper, name, JobPriority::Normal, &whole);
        if (!Push(helper) && helper.Claim())
            RunTask(helper);
    }
    // Dekker's pair of the worker's announcement in WorkerLoop.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    Wake(u32(std::min<size_t>(helpers, 2)));

    loop.Work();
    Finish(whole);

    // The helpers nobody took have nothing left to do; the others finish what they are at.
    const auto match = [slot = all.slot](const Task& task, u32) {
        return task.parent.load(std::memory_order_relaxed) == slot;
    };
    u32 idle = 0;
    while (!IsFinished(all))
    {
        if (Task* helper = own ? queue.take(mark, match) : queue.pick(match))
        {
            RunTask(*helper);
            idle = 0;
        }
        else
            Rest(all, idle, 1);
    }
}

void TaskManager::RunInBackground(const pcstr name, Loop& loop, const size_t helpers)
{
    Background& background = *m_background;
    const Task* const job = s_thread.running;
    Background::OpenLoop open{ loop, name, job && OfBackground(*job) ? job->priority : s_thread.priority, helpers };
    {
        std::lock_guard lock(background.lock);
        background.loops.push_back(&open);
    }
    if (helpers < 4)
    {
        for (size_t i = 0; i < helpers; ++i)
            background.work.notify_one();
    }
    else
        background.work.notify_all();

    loop.Work();

    std::unique_lock lock(background.lock);
    std::erase(background.loops, &open);
    background.helper_left.wait(lock, [&open] { return !open.helping; });
}

// The lane of the background.

void TaskManager::SetInPlay(const bool in_play)
{
    Background& background = *m_background;
    if (background.in_play.load(std::memory_order_relaxed) == in_play)
        return;
    {
        std::lock_guard lock(background.lock);
        background.in_play = in_play;
        background.limit = in_play ? std::max<size_t>(m_count / 4, 2) : background.count - 1;
    }
    if (!in_play)
        background.work.notify_all();
}

// How the thread competes with the others for what it does next: what somebody waits for like any thread, the rest below
// the frame, and in play on the economical cores of a processor that has them.
void TaskManager::SetPace(const JobPriority priority) const
{
    const bool economical = m_cores_differ && priority != JobPriority::High &&
        m_background->in_play.load(std::memory_order_relaxed);
    const int pace = int(priority) * 2 + economical;
    if (s_thread.pace == pace)
        return;
    s_thread.pace = pace;
    constexpr Platform::ThreadPriority levels[JOB_PRIORITIES] = {
        Platform::ThreadPriority::normal, Platform::ThreadPriority::below_normal, Platform::ThreadPriority::lowest };
    Platform::set_thread_priority(levels[size_t(priority)]);
    Platform::set_thread_pace(economical ? Platform::ThreadPace::economical : Platform::ThreadPace::fast);
}

void TaskManager::BackgroundLoop(const size_t id)
{
    s_thread.id = id;
    s_thread.background = true;
    Background& background = *m_background;
    JobPriority left = JobPriority::High; // whose place this thread has just given up
    std::unique_lock lock(background.lock);
    for (;;)
    {
        const Background::Piece piece = background.pick();
        if (!piece.task && !piece.loop)
        {
            if (background.stopping)
                return;
            background.work.wait(lock);
            continue;
        }
        background.occupy(piece.priority);
        // The place is another thread's when this one goes on with something else: a job may lie there for want of it.
        if (left != JobPriority::High && left != piece.priority)
            background.work.notify_one();
        left = piece.priority;
        lock.unlock();

        SetPace(piece.priority);
        s_thread.priority = piece.priority;
        if (piece.task)
            Call(*piece.task);
        else
        {
            const Prof::Zone zone(piece.loop->name);
            piece.loop->loop.Work([&background, &piece] { return !background.fit(piece.priority, 0); });
        }

        // What is held for a moment here others want as well: a thread that gives way to all of them could keep it long.
        SetPace(JobPriority::High);
        if (piece.task)
            Finish(*piece.task);

        lock.lock();
        background.vacate(piece.priority);
        if (piece.loop)
            background.leave(*piece.loop);
    }
}
