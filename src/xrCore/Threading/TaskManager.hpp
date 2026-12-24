// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Task.hpp"
#include "xrCore/Prof.h" // a task names what it does by a zone

#include <atomic>
#include <memory>
#include <thread>

// The scheduler: the primary thread and a worker for every other processor thread. Each has a deque of its own - its
// owner takes the newest task, the others steal the oldest - so what a thread waits for is what it meets first. A
// thread that is no worker (a loading thread, a service's) may push and wait as well.
class TaskManager final : Noncopyable
{
public:
    TaskManager();
    ~TaskManager();

    // Made and not started yet: it may be given to PushTask or RunTask, or get children first.
    template <typename Function>
    [[nodiscard]] Task& CreateTask(Function&& function)
    {
        Task& task = AllocateTask();
        task.Prepare(std::forward<Function>(function), nullptr);
        return task;
    }

    template <typename Function>
    [[nodiscard]] Task& CreateTask(Task& parent, Function&& function)
    {
        Task& task = AllocateTask();
        task.Prepare(std::forward<Function>(function), &parent);
        return task;
    }

    void PushTask(Task& task) noexcept;
    static void RunTask(Task& task);

    template <typename Function>
    Task& AddTask(Function&& function)
    {
        Task& task = CreateTask(std::forward<Function>(function));
        PushTask(task);
        return task;
    }

    template <typename Function>
    Task& AddTask(Task& parent, Function&& function)
    {
        Task& task = CreateTask(parent, std::forward<Function>(function));
        PushTask(task);
        return task;
    }

    // The caller runs other tasks meanwhile, and sleeps when there is none.
    void Wait(const Task& task);

    // Calls `run` for every index below `count`, on this thread and the workers that are free, and returns when all
    // are done.
    template <typename Function>
    void ForEachIndex(const size_t count, const Function& run)
    {
        RunIndices(count, &run, [](const void* context, const size_t index) {
            (*static_cast<const Function*>(context))(index);
        });
    }

    [[nodiscard]] size_t GetWorkersCount() const noexcept { return m_count; }
    // size_t(-1) on a thread that is no worker.
    [[nodiscard]] static size_t GetCurrentWorkerID() noexcept;

    [[nodiscard]] size_t GetExecutedCount() const noexcept;

private:
    struct Worker;
    static thread_local Worker* s_self;

    const size_t m_count;
    // One more than the workers: the last deque is that of all the other threads.
    std::unique_ptr<Worker[]> m_workers;
    std::unique_ptr<std::thread[]> m_threads;

    alignas(64) std::atomic<u32> m_news{}; // what an idle worker sleeps on
    std::atomic<u32> m_sleeping{};         // workers about to sleep on it
    std::atomic<bool> m_stop{};

    [[nodiscard]] Task& AllocateTask() noexcept;
    void WorkerLoop(size_t id);
    [[nodiscard]] Task* FindTask() noexcept;
    [[nodiscard]] Task* Steal() noexcept;
    void Wake(u32 count) noexcept;
    void WaitIdle(const Task& task, u32& idle) const;
    void RunIndices(size_t count, const void* context, void (*run)(const void*, size_t));
};

extern xr_unique_ptr<TaskManager> TaskScheduler;
