// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "Task.hpp"
#include "xrCommon/xr_smart_pointers.h"

#include <atomic>
#include <concepts>
#include <cstddef>
#include <memory>
#include <new>
#include <thread>
#include <type_traits>
#include <utility>

// The scheduler. It has two lanes.
//
// The frame's: short work somebody waits for within the frame. The primary thread and a worker for every other processor
// thread have a deque each: the owner takes the newest task, the others steal the oldest. A thread that is no worker
// may add and wait as well.
//
// The background's: work of any length that no frame waits for, by priority and then in the order it came, on threads
// that give way to those of the frame. While the player plays only a part of them is at work.
//
// Whoever waits runs what it waits for, if nobody has begun it, and what belongs to it; never anything else, so a wait
// is no longer than its own work.
//
// A name lives as long as the program; a profiler shows it for every piece of the work, whichever thread does it.
class TaskManager final : Noncopyable
{
public:
    TaskManager();
    ~TaskManager();

    // Finishes the work of the background and ends the threads. Called before what the work uses is gone. The jobs of low
    // priority nobody has begun are left undone, then and later; whatever else comes later is done where it is added.
    void Stop();

    // A task of the frame: void() or void(TaskHandle self).
    template <typename Function>
    TaskHandle AddTask(const pcstr name, Function&& function)
    {
        return Begin(Fill(TakeSlot(), std::forward<Function>(function)), name, JobPriority::Normal, {}, {});
    }

    // A part of a task that has not finished, as a rule added by it: the parent is finished when its parts are.
    template <typename Function>
    TaskHandle AddTask(const pcstr name, const TaskHandle parent, Function&& function)
    {
        return Begin(Fill(TakeSlot(), std::forward<Function>(function)), name, JobPriority::Normal, parent, {});
    }

    template <typename Function>
    TaskHandle AddTask(const pcstr name, const After& after, Function&& function)
    {
        return Begin(Fill(TakeSlot(), std::forward<Function>(function)), name, JobPriority::Normal, {}, after);
    }

    // A job of the background. One added after the last of its owner is a queue: they run one by one, in their order.
    // After Stop() it is done within this call: whoever adds it holds no lock the job takes, or uses AddServiceJob.
    template <typename Function>
    TaskHandle AddJob(const JobPriority priority, const pcstr name, Function&& function)
    {
        return Begin(Fill(TakeJobSlot(), std::forward<Function>(function)), name, priority, {}, {});
    }

    template <typename Function>
    TaskHandle AddJob(const JobPriority priority, const pcstr name, const After& after, Function&& function)
    {
        return Begin(Fill(TakeJobSlot(), std::forward<Function>(function)), name, priority, {}, after);
    }

    // The job a service sends to work off its own queue, with the lock held that the job takes. The service ends before the
    // scheduler does: after Stop() the job is finished without having run.
    template <typename Function>
    TaskHandle AddServiceJob(const JobPriority priority, const pcstr name, Function&& function)
    {
        return Begin(Fill(TakeJobSlot(), std::forward<Function>(function)), name, priority, {}, {}, true);
    }

    [[nodiscard]] bool IsFinished(TaskHandle handle) const noexcept;

    // Of a task of either lane; a task of the frame waits for none of the background.
    void Wait(TaskHandle handle);

    // Calls `run` for every index below `count`, on this thread and the free ones of its lane, and returns when all are
    // done.
    template <typename Function>
    void ForEachIndex(const pcstr name, const size_t count, const Function& run)
    {
        RunIndices(name, count, &run, [](const void* context, const size_t index) {
            (*static_cast<const Function*>(context))(index);
        });
    }

    // While the player plays the background keeps to a quarter of the processor.
    void SetInPlay(bool in_play);

    // Threads that do the work of the frame, the primary one among them.
    [[nodiscard]] size_t GetWorkersCount() const noexcept { return m_count; }

    // Every thread of the two lanes has a number of its own below the count of them, the primary one 0: for what is
    // kept once for a thread. size_t(-1) on any other thread.
    [[nodiscard]] static size_t GetCurrentWorkerID() noexcept;
    [[nodiscard]] size_t GetThreadsCount() const noexcept;

    [[nodiscard]] size_t GetExecutedCount() const noexcept;

private:
    static constexpr u32 NONE = ~0u;
    static constexpr u32 CLOSED = NONE - 1; // the successors of a finished task

    // Three cache lines: the callable, kept in place, and what the scheduler knows of the task.
    struct alignas(64) Task
    {
        // A slot is free, being filled, waiting for a thread, or run by the one that took it.
        enum Phase : u32 { Free, Made, Queued, Taken };
        static constexpr u32 PHASES = 4;
        static constexpr size_t DATA_SIZE = 104;
        using Call = void(Task&, bool run);

        alignas(std::max_align_t) std::byte data[DATA_SIZE];
        Call* call{};
        pcstr name{};
        std::atomic<u64> successors{}; // the generation, and below it the first of those that begin after this one
        std::atomic<TaskHandle> after[After::MOST]{};
        std::atomic<u32> life{ PHASES }; // the generation and, in the last two bits, the phase
        std::atomic<u32> jobs{};         // the task itself and its unfinished parts
        std::atomic<u32> waits{};        // unfinished tasks it begins after, and one while it is being added
        std::atomic<u32> group{};        // the slot of the task it is a part of in the end, or its own
        std::atomic<u32> parent{};
        u32 slot{};
        u32 next[After::MOST]{}; // the successor of after[i] that follows this one
        JobPriority priority{};
        bool of_service{};

        [[nodiscard]] TaskHandle Handle() const noexcept
        {
            return { slot, life.load(std::memory_order_relaxed) / PHASES };
        }

        template <typename Match>
        [[nodiscard]] bool Claim(const Match& match) noexcept
        {
            u32 seen = life.load(std::memory_order_acquire);
            return seen % PHASES == Queued && match(*this, seen / PHASES) &&
                life.compare_exchange_strong(seen, seen + 1, std::memory_order_acq_rel, std::memory_order_relaxed);
        }
        // Of all who meet the task in a deque or by its handle, one gets true, and it runs the task.
        [[nodiscard]] bool Claim() noexcept
        {
            return Claim([](const Task&, u32) { return true; });
        }
        [[nodiscard]] bool Claim(const TaskHandle handle) noexcept
        {
            return Claim([handle](const Task&, const u32 generation) { return generation == handle.generation; });
        }
    };
    static_assert(sizeof(Task) == 192);

    struct Worker;
    struct Background;
    struct Loop;
    struct Thread; // what a thread is to the scheduler
    static thread_local Thread s_thread;

    // What the workers tell each other of sleep, on a line of its own.
    alignas(64) std::atomic<u32> m_news{}; // what an idle worker sleeps on
    std::atomic<u32> m_sleeping{};         // workers about to sleep on it
    std::atomic<bool> m_stop{};
    [[maybe_unused]] std::byte m_rest_of_line[64 - 2 * sizeof(std::atomic<u32>) - sizeof(std::atomic<bool>)]{};

    const size_t m_count;
    const bool m_cores_differ;
    // One more than the workers: the last deque is that of all the other threads.
    std::unique_ptr<Worker[]> m_workers;
    std::unique_ptr<Threading::OwnThread[]> m_threads;
    std::unique_ptr<Background> m_background;

    template <typename Function>
    static Task& Fill(Task& task, Function&& function)
    {
        using Callable = std::decay_t<Function>;
        static_assert(std::invocable<Callable&, TaskHandle> || std::invocable<Callable&>,
            "A task is void() or void(TaskHandle)");
        static_assert(sizeof(Callable) <= Task::DATA_SIZE,
            "The callable does not fit a task: capture less, or by reference");
        static_assert(alignof(Callable) <= alignof(std::max_align_t));

        ::new (task.data) Callable(std::forward<Function>(function));
        task.call = [](Task& self, const bool run) {
            Callable& callable = *std::launder(reinterpret_cast<Callable*>(self.data));
            if (run)
            {
                if constexpr (std::invocable<Callable&, TaskHandle>)
                    callable(self.Handle());
                else
                    callable();
            }
            callable.~Callable();
        };
        return task;
    }

    [[nodiscard]] Task& TakeSlot();
    [[nodiscard]] Task& TakeJobSlot();
    [[nodiscard]] Task& At(u32 slot) const noexcept;
    [[nodiscard]] bool OfBackground(const Task& task) const noexcept;

    void Prepare(Task& task, pcstr name, JobPriority priority, Task* parent) noexcept;
    TaskHandle Begin(
        Task& task, pcstr name, JobPriority priority, TaskHandle parent, const After& after, bool of_service = false);
    void Follow(Task& task, u32 index, TaskHandle first) noexcept;
    void Met(Task& task);
    [[nodiscard]] bool Push(Task& task) noexcept;
    void Drop(Task& task, TaskHandle handle);
    void Call(Task& task);
    void Finish(Task& task);
    void RunTask(Task& task)
    {
        Call(task);
        Finish(task);
    }

    void WorkerLoop(size_t id);
    [[nodiscard]] Task* FindTask() noexcept;
    [[nodiscard]] Task* Steal() noexcept;
    [[nodiscard]] Task* FindOf(u32 group) noexcept;
    void Wake(u32 count) noexcept;
    [[nodiscard]] TaskHandle Before(TaskHandle handle) const noexcept;
    void Join(TaskHandle handle);
    void Rest(TaskHandle handle, u32& idle, u32 milliseconds) const;

    [[nodiscard]] bool AtJob() const noexcept;
    void RunIndices(pcstr name, size_t count, const void* context, void (*run)(const void*, size_t));
    void RunInFrame(pcstr name, Loop& loop, size_t helpers);
    void RunInBackground(pcstr name, Loop& loop, size_t helpers);
    void BackgroundLoop(size_t id);
    void SetPace(JobPriority priority) const;
};

extern xr_unique_ptr<TaskManager> TaskScheduler;
