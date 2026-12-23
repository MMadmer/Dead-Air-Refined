// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"

#include <atomic>
#include <concepts>
#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

// A piece of work of the scheduler: a callable kept in place, two cache lines with what the scheduler knows of it. A
// task is done when its callable has returned and every child it was given has finished.
class Task final : Noncopyable
{
    friend class TaskManager;

public:
    static constexpr size_t SIZE = 128;
    static constexpr size_t DATA_SIZE = SIZE - 2 * sizeof(void*) - sizeof(u64);

    [[nodiscard]] bool IsFinished() const noexcept { return m_jobs.load(std::memory_order_acquire) == 0; }

private:
    using Call = void(Task&);

    alignas(std::max_align_t) std::byte m_data[DATA_SIZE];
    Call* m_call{};
    Task* m_parent{};
    std::atomic<u32> m_jobs{}; // the task itself and its unfinished children

    Task() = default;

    template <typename Function>
    void Prepare(Function&& function, Task* parent)
    {
        using Callable = std::decay_t<Function>;
        static_assert(std::invocable<Callable&, Task&> || std::invocable<Callable&>, "A task is void() or void(Task&)");
        static_assert(sizeof(Callable) <= DATA_SIZE, "The callable does not fit a task: capture less, or by reference");
        static_assert(alignof(Callable) <= alignof(std::max_align_t));

        ::new (m_data) Callable(std::forward<Function>(function));
        m_call = [](Task& task) {
            Callable& callable = *std::launder(reinterpret_cast<Callable*>(task.m_data));
            if constexpr (std::invocable<Callable&, Task&>)
                callable(task);
            else
                callable();
            callable.~Callable();
        };
        m_parent = parent;
        m_jobs.store(1, std::memory_order_relaxed);
        if (parent)
        {
            VERIFY2(!parent->IsFinished(), "A child is given to a task that has finished");
            parent->m_jobs.fetch_add(1, std::memory_order_relaxed);
        }
    }
};

static_assert(sizeof(Task) == Task::SIZE);
