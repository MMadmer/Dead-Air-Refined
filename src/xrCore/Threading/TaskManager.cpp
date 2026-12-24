// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "TaskManager.hpp"
#include "Lock.hpp"
#include "ScopeLock.hpp"
#include "xrCore/Hitches.h"

#include <SDL3/SDL_events.h>
#include <immintrin.h>

#pragma comment(lib, "synchronization.lib")

xr_unique_ptr<TaskManager> TaskScheduler;

namespace
{
constexpr size_t CAPACITY = 1024;
constexpr size_t MASK = CAPACITY - 1;

// Threads asleep in Wait: a finished task makes a system call only when there is one.
std::atomic<u32> s_waiting{};

// Looks at the queues, with longer and longer pauses between them, before a waiting thread goes to sleep: about 30
// microseconds, what a sleep and a waking cost together.
constexpr u32 IDLE_LOOKS = 24;
} // namespace

// The deque is Chase and Lev's with the memory orders of Le, Pop, Cohen and Zappa Nardelli (PPoPP 2013), of a fixed
// size: a push that finds it full says so, and the caller runs the task itself.
struct alignas(64) TaskManager::Worker
{
    alignas(64) std::atomic<s64> top{};
    alignas(64) std::atomic<s64> bottom{};
    std::atomic<size_t> executed{};
    size_t allocated{};
    size_t id{};
    u32 random{};
    Lock outside; // the deque of the threads that are no workers has many owners, one at a time
    alignas(64) std::atomic<Task*> tasks[CAPACITY]{};
    Task storage[CAPACITY];

    // The storage is a ring: a finished task stays what it is for as long as it takes to make as many as fit.
    Task& allocate() noexcept
    {
        for (;;)
        {
            for (size_t i = 0; i < CAPACITY; ++i)
            {
                Task& task = storage[allocated++ & MASK];
                if (task.IsFinished())
                    return task;
            }
            SwitchToThread();
        }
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

    s64 size() const noexcept { return bottom.load(std::memory_order_relaxed) - top.load(std::memory_order_relaxed); }

    u32 next_random() noexcept
    {
        random = random * 0x9e3779b1u + 0xba5703f5u;
        return random >> 16;
    }
};

thread_local TaskManager::Worker* TaskManager::s_self = nullptr;

TaskManager::TaskManager()
    : m_count(std::max(std::thread::hardware_concurrency(), 1u)), m_workers(std::make_unique<Worker[]>(m_count + 1)),
      m_threads(std::make_unique<std::thread[]>(m_count))
{
    for (size_t i = 0; i <= m_count; ++i)
    {
        m_workers[i].id = i;
        m_workers[i].random = u32(i + 1) * 0xba5703f5u;
    }
    s_self = &m_workers[0];
    for (size_t i = 1; i < m_count; ++i)
        m_threads[i] = Threading::RunThread("Task Worker", &TaskManager::WorkerLoop, this, i);
}

TaskManager::~TaskManager()
{
    while (Task* task = FindTask())
        RunTask(*task);

    m_stop.store(true, std::memory_order_seq_cst);
    m_news.fetch_add(1, std::memory_order_seq_cst);
    WakeByAddressAll(&m_news);
    for (size_t i = 1; i < m_count; ++i)
        m_threads[i].join();
    s_self = nullptr;
}

size_t TaskManager::GetCurrentWorkerID() noexcept { return s_self ? s_self->id : size_t(-1); }

size_t TaskManager::GetExecutedCount() const noexcept
{
    size_t executed = 0;
    for (size_t i = 0; i <= m_count; ++i)
        executed += m_workers[i].executed.load(std::memory_order_relaxed);
    return executed;
}

Task& TaskManager::AllocateTask() noexcept
{
    if (s_self)
        return s_self->allocate();

    Worker& others = m_workers[m_count];
    ScopeLock lock(&others.outside);
    Task& task = others.allocate();
    task.m_jobs.store(1, std::memory_order_relaxed); // taken before the lock is let go
    return task;
}

void TaskManager::Wake(const u32 count) noexcept
{
    const u32 sleeping = m_sleeping.load(std::memory_order_seq_cst);
    if (!sleeping)
        return;
    m_news.fetch_add(1, std::memory_order_seq_cst);
    for (u32 i = std::min(count, sleeping); i; --i)
        WakeByAddressSingle(&m_news);
}

void TaskManager::PushTask(Task& task) noexcept
{
    bool pushed;
    if (s_self)
        pushed = s_self->push(task);
    else
    {
        Worker& others = m_workers[m_count];
        ScopeLock lock(&others.outside);
        pushed = others.push(task);
    }
    if (!pushed)
    {
        RunTask(task);
        return;
    }
    // Dekker's pair of the worker's announcement in WorkerLoop.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    Wake(1);
}

void TaskManager::RunTask(Task& task)
{
    {
        const Prof::Zone zone("task");
        task.m_call(task);
    }
    if (s_self)
        s_self->executed.store(s_self->executed.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);

    for (Task* it = &task; it;)
    {
        Task* const parent = it->m_parent; // a finished task may be another one a moment later
        if (it->m_jobs.fetch_sub(1, std::memory_order_seq_cst) != 1)
            break;
        if (s_waiting.load(std::memory_order_seq_cst))
            WakeByAddressAll(&it->m_jobs);
        it = parent;
    }
}

Task* TaskManager::Steal() noexcept
{
    const auto from = [this](Worker& victim) -> Task* {
        if (victim.size() <= 0)
            return nullptr;
        Task* task = victim.steal();
        // Whoever comes for work and sees more of it brings two along: a burst of tasks wakes the workers as a tree,
        // not one by one from the thread that pushed them.
        if (const s64 left = task ? victim.size() : 0; left > 0)
            Wake(u32(std::min<s64>(left, 2)));
        return task;
    };

    // Most of a frame's work begins on the primary thread.
    if (s_self != &m_workers[0])
    {
        if (Task* task = from(m_workers[0]))
            return task;
    }

    const size_t queues = m_count + 1;
    size_t index = (s_self ? s_self->next_random() : 0u) % queues;
    for (size_t i = 0; i < queues; ++i, index = index + 1 == queues ? 0 : index + 1)
    {
        if (&m_workers[index] == s_self || index == 0)
            continue;
        if (Task* task = from(m_workers[index]))
            return task;
    }
    return nullptr;
}

Task* TaskManager::FindTask() noexcept
{
    if (s_self)
    {
        if (Task* task = s_self->pop())
            return task;
    }
    return Steal();
}

void TaskManager::WorkerLoop(const size_t id)
{
    s_self = &m_workers[id];
    while (!m_stop.load(std::memory_order_acquire))
    {
        if (Task* task = FindTask())
        {
            RunTask(*task);
            continue;
        }

        // Announced before the last look at the queues: PushTask reads the count after it pushed, so one of the two
        // always sees the other and no task waits for a worker that went to sleep past it.
        u32 seen = m_news.load(std::memory_order_seq_cst);
        m_sleeping.fetch_add(1, std::memory_order_seq_cst);
        Task* task = FindTask();
        if (!task && !m_stop.load(std::memory_order_seq_cst))
            WaitOnAddress(&m_news, &seen, sizeof(seen), INFINITE);
        m_sleeping.fetch_sub(1, std::memory_order_relaxed);
        if (task)
            RunTask(*task);
    }
}

void TaskManager::WaitIdle(const Task& task, u32& idle) const
{
    const bool primary = s_self == &m_workers[0];
    if (primary && xrDebug::ProcessingFailure())
        SDL_PumpEvents(); // the failure's window of another thread needs this one's messages

    if (idle < IDLE_LOOKS)
    {
        for (u32 i = 0; i < 1u << std::min(idle / 2, 6u); ++i)
            _mm_pause();
        ++idle;
        return;
    }

    s_waiting.fetch_add(1, std::memory_order_seq_cst);
    u32 jobs = task.m_jobs.load(std::memory_order_seq_cst);
    // The limit is for what else may come: a failure's window, a task this thread could take.
    if (jobs)
        WaitOnAddress(const_cast<std::atomic<u32>*>(&task.m_jobs), &jobs, sizeof(jobs), 1);
    s_waiting.fetch_sub(1, std::memory_order_relaxed);
}

void TaskManager::Wait(const Task& task)
{
    if (task.IsFinished())
        return;
    const Hitches::Wait wait(Hitches::For::Tasks);
    u32 idle = 0;
    while (!task.IsFinished())
    {
        if (Task* other = FindTask())
        {
            RunTask(*other);
            idle = 0;
        }
        else
            WaitIdle(task, idle);
    }
}

void TaskManager::RunIndices(const size_t count, const void* context, void (*run)(const void*, size_t))
{
    struct Loop
    {
        std::atomic<size_t> next{};
        size_t count;
        const void* context;
        void (*run)(const void*, size_t);

        void Work()
        {
            for (size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < count;)
                run(context, i);
        }
    } loop{ {}, count, context, run };

    const size_t helpers = std::min(count, m_count) - (count ? 1 : 0);
    if (!helpers)
    {
        loop.Work();
        return;
    }

    Task& group = CreateTask([&loop] { loop.Work(); });
    const s64 mark = s_self ? s_self->bottom.load(std::memory_order_relaxed) : 0;
    for (size_t i = 0; i < helpers; ++i)
    {
        Task& helper = CreateTask(group, [&loop] { loop.Work(); });
        if (!s_self)
            PushTask(helper);
        else if (!s_self->push(helper))
            RunTask(helper);
    }
    if (s_self)
    {
        std::atomic_thread_fence(std::memory_order_seq_cst);
        Wake(u32(std::min<size_t>(helpers, 2)));
    }
    RunTask(group);

    if (!s_self)
    {
        Wait(group);
        return;
    }
    // Only what was pushed since: the helpers nobody took, and nothing long that has no part in this loop.
    u32 idle = 0;
    while (!group.IsFinished())
    {
        Task* own = s_self->bottom.load(std::memory_order_relaxed) > mark ? s_self->pop() : nullptr;
        if (own)
        {
            RunTask(*own);
            idle = 0;
        }
        else
            WaitIdle(group, idle);
    }
}
