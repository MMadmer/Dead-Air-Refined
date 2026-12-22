/*
    Copyright (c) 2014-2021 OpenXRay

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.
*/
#include "stdafx.h"

#include "Task.hpp"
#include "TaskManager.hpp"

#include "ScopeLock.hpp"

#include <thread>
#include <SDL3/SDL_events.h>

#include "Math/fast_lc16.hpp"

#if defined(XR_ARCHITECTURE_X86) || defined(XR_ARCHITECTURE_X64) || defined(XR_ARCHITECTURE_E2K)
#include <immintrin.h>
#elif defined(XR_ARCHITECTURE_ARM) || defined(XR_ARCHITECTURE_ARM64)
#include "sse2neon/sse2neon.h"
#elif defined(XR_ARCHITECTURE_RISCV)
#include "sse2rvv/sse2rvv.h"
#elif defined(XR_ARCHITECTURE_PPC64)
#include <xmmintrin.h>
#else
#error Add your platform here
#endif

xr_unique_ptr<TaskManager> TaskScheduler;

static constexpr size_t OTHER_THREADS_COUNT = 1; // Primary and Secondary thread

class TaskStorageSize
{
    template <int E, typename Dummy = void> // XXX: remove Dummy workaround when gcc will finally match the standard
    struct PowerOfTwo
    {
        static constexpr size_t value = 2 * PowerOfTwo<E - 1>::value;
    };

    template <typename Dummy>
    struct PowerOfTwo<0, Dummy>
    {
        static constexpr size_t value = 1;
    };

public:
    template <size_t Power>
    static constexpr size_t Get()
    {
        return PowerOfTwo<Power>::value;
    }
};

static constexpr size_t TASK_STORAGE_SIZE = TaskStorageSize::Get<12>(); // 4096 tasks
static constexpr size_t TASK_STORAGE_MASK = TASK_STORAGE_SIZE - 1;

class TaskAllocator
{
    size_t m_allocated{};
    Task   m_storage[TASK_STORAGE_SIZE];

public:
    Task* allocate() noexcept
    {
        Task* task = &m_storage[m_allocated++ & TASK_STORAGE_MASK];
        VERIFY(task->IsFinished());
        return task;
    }
} static thread_local s_tl_allocator;

// Multi producer
// Multi consumer
class TaskQueue
{
    // Producers and consumers update these independently on the hot path.
    alignas(64) std::atomic_size_t m_head_pos{};
    alignas(64) std::atomic_size_t m_tail_pos{};
    Task*               m_storage[TASK_STORAGE_SIZE]{};

public:
    void push(Task* task) noexcept
    {
        const auto task_pos = m_tail_pos.fetch_add(1, std::memory_order_acq_rel);
        VERIFY2(task_pos - m_head_pos.load(std::memory_order_acquire) < TASK_STORAGE_SIZE, "Task queue overflow");
        m_storage[task_pos & TASK_STORAGE_MASK] = task;
    }

    Task* pop() noexcept
    {
        // A lost race means someone took a task, not that the queue is empty: the worker going to sleep has to see the
        // next one.
        size_t head_pos = m_head_pos.load(std::memory_order_acquire);
        while (Task* task = m_storage[head_pos & TASK_STORAGE_MASK])
        {
            if (m_head_pos.compare_exchange_weak(head_pos, head_pos + 1, std::memory_order_acq_rel))
            {
                m_storage[head_pos & TASK_STORAGE_MASK] = nullptr;
                return task;
            }
        }
        return nullptr;
    }

    Task* steal() noexcept
    {
        return pop();
    }

    size_t size() const noexcept
    {
        const size_t tail = m_tail_pos.load(std::memory_order_acquire);
        const size_t head = m_head_pos.load(std::memory_order_acquire);
        return tail - head;
    }

    bool empty() const noexcept
    {
        return size() == 0;
    }
};

struct TaskWorkerStats
{
    size_t allocatedTasks{};
    size_t pushedTasks{};
    size_t finishedTasks{};
};

class TaskWorker : public TaskQueue, public TaskWorkerStats
{
public:
    fast_lc16        random{ this };
    size_t           id    { size_t(-1) };
} static thread_local s_tl_worker;

TaskManager::TaskManager()
{
    ZoneScoped;
    workers.reserve(std::thread::hardware_concurrency());
    RegisterThisThreadAsWorker();
}

void TaskManager::SpawnThreads()
{
    ZoneScoped;

    const u32 threads = workers.capacity() - OTHER_THREADS_COUNT;
    workerThreads.reserve(threads);

    for (u32 i = 0; i < threads; ++i)
    {
        workerThreads.emplace_back(Threading::RunThread("Task Worker", &TaskManager::TaskWorkerStart, this));
    }
}

TaskManager::~TaskManager()
{
    ZoneScoped;
    shouldStop.store(true, std::memory_order_release);

    // Event::Set() wakes up only one thread
    // Try to wake all of them
    const auto count = workerThreads.size();
    for (size_t i = 0; i < count; ++i)
        newWorkArrived.Set();

    // Finish all pending tasks
    while (Task* t = s_tl_worker.pop())
    {
        ExecuteTask(*t);
    }

    UnregisterThisThreadAsWorker();
    while (!workers.empty())
    {
        newWorkArrived.Set();
        Sleep(0);
    }
    for (auto& thread : workerThreads)
    {
        if (thread.joinable())
            thread.join();
    }
}

void TaskManager::RegisterThisThreadAsWorker()
{
    ZoneScoped;
    std::lock_guard guard{ workersLock };

    R_ASSERT2(workers.size() < std::thread::hardware_concurrency(),
        "You must change OTHER_THREADS_COUNT if you want to register more custom threads.");

    s_tl_worker.id = workers.size();
    workers.emplace_back(&s_tl_worker);
}

void TaskManager::UnregisterThisThreadAsWorker()
{
    ZoneScoped;
    std::lock_guard guard{ workersLock };

    shouldPause.store(true, std::memory_order_release);
    while (activeWorkersCount.load(std::memory_order_relaxed))
        Sleep(2);

    s_tl_worker.id = size_t(-1);

    const auto it = std::find(workers.begin(), workers.end(), &s_tl_worker);
    if (it != workers.end())
        workers.erase(it);

    shouldPause.store(false, std::memory_order_release);
}

void TaskManager::SetThreadStatus(bool active) noexcept
{
    if (active)
        activeWorkersCount.fetch_add(1, std::memory_order_relaxed);
    else
        activeWorkersCount.fetch_sub(1, std::memory_order_relaxed);
}

void TaskManager::TaskWorkerStart()
{
    RegisterThisThreadAsWorker();
    SetThreadStatus(true);

    while (!shouldStop.load(std::memory_order_consume))
    {
        if (!shouldPause.load(std::memory_order_consume))
        {
            if (ExecuteOneTask())
                continue;
        }

        // Announced before the last look at the queues: PushTask reads the count after it pushed, so one of the two
        // always sees the other and no task waits for a worker that went to sleep past it. The look runs while the
        // worker still counts as active: unregistering a worker waits for the active ones before it edits the list.
        sleepingWorkersCount.fetch_add(1, std::memory_order_seq_cst);
        const bool found_work = !shouldPause.load(std::memory_order_consume) &&
            !shouldStop.load(std::memory_order_consume) && ExecuteOneTask();
        if (!found_work)
        {
            SetThreadStatus(false);
            do
            {
                newWorkArrived.Wait();
            } while (shouldPause.load(std::memory_order_consume));
            SetThreadStatus(true);
        }
        sleepingWorkersCount.fetch_sub(1, std::memory_order_relaxed);
    }

    SetThreadStatus(false);

    // Finish all pending tasks
    while (Task* t = s_tl_worker.pop())
    {
        ExecuteTask(*t);
    }

    // Prepare to exit
    UnregisterThisThreadAsWorker();
}

Task* TaskManager::TryToSteal() const
{
    const size_t workerCount = workers.size();
    if (workerCount <= 1)
        return nullptr;

    const auto stealFrom = [this](TaskWorker& worker) -> Task*
    {
        if (Task* task = worker.steal())
        {
            if (!worker.empty() && sleepingWorkersCount.load(std::memory_order_seq_cst))
                newWorkArrived.Set();
            return task;
        }
        return nullptr;
    };

    // Most frame work originates on the primary worker.
    if (s_tl_worker.id != 0)
    {
        if (Task* task = stealFrom(*workers[0]))
            return task;
    }

    const size_t firstWorker = s_tl_worker.random() % workerCount;
    for (size_t offset = 0; offset < workerCount; ++offset)
    {
        const size_t workerIndex = (firstWorker + offset) % workerCount;
        if (workerIndex == s_tl_worker.id || (s_tl_worker.id != 0 && workerIndex == 0))
            continue;

        if (Task* task = stealFrom(*workers[workerIndex]))
            return task;
    }
    return nullptr;
}

Task* TaskManager::AllocateTask() noexcept
{
    ++s_tl_worker.allocatedTasks;
    return s_tl_allocator.allocate();
}

void TaskManager::PushTask(Task& task) noexcept
{
    s_tl_worker.push(&task);
    // Dekker's pair of the worker's announcement in TaskWorkerStart.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (sleepingWorkersCount.load(std::memory_order_seq_cst))
        newWorkArrived.Set();
    ++s_tl_worker.pushedTasks;
}

void TaskManager::ExecuteTask(Task& task)
{
    task();
    ++s_tl_worker.finishedTasks;
}

void TaskManager::RunTask(Task& task)
{
    ExecuteTask(task);
}

void TaskManager::Wait(const Task& task, bool updateSystemEvents /*= false*/) const
{
    ZoneScoped;
    while (!task.IsFinished())
    {
        // Nothing to steal: the pause keeps this spin off the queues' cache lines and hands the core's other thread its
        // share of the time, which on a laptop the GPU pays for.
        if (!ExecuteOneTask())
            _mm_pause();
        if (s_tl_worker.id == 0 && (xrDebug::ProcessingFailure() || updateSystemEvents))
            SDL_PumpEvents(); // Necessary to prevent dead locks
    }
}

bool TaskManager::ExecuteOneTask() const
{
    Task* task = s_tl_worker.pop();

    if (!task)
        task = TryToSteal();

    if (task)
    {
        ExecuteTask(*task);
        return true;
    }
    return false;
}

size_t TaskManager::GetWorkersCount() const noexcept
{
    return workers.size();
}

size_t TaskManager::GetCurrentWorkerID() noexcept
{
    return s_tl_worker.id;
}

void TaskManager::GetStats(size_t& allocated, size_t& pushed, size_t& finished)
{
    std::lock_guard guard{ workersLock };
    for (const TaskWorker* worker : workers)
    {
        allocated += worker->allocatedTasks;
        pushed += worker->pushedTasks;
        finished += worker->finishedTasks;
    }
}
