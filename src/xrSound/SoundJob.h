// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/Threading/TaskManager.hpp"

// Work of one owner on the task threads, one piece at a time: whoever starts it is the one to ask and to wait.
class SoundJob final : Noncopyable
{
public:
    // Where the output is made rather than heard, all is done on the spot: what comes out never depends on a thread.
    static inline bool on_the_spot = false;

    ~SoundJob() { wait(); }

    [[nodiscard]] bool busy() const { return m_busy.load(std::memory_order_acquire); }

    template <typename Function>
    void start(Function&& work)
    {
        VERIFY(!busy());
        if (on_the_spot)
        {
            work();
            return;
        }
        m_busy.store(true, std::memory_order_relaxed);
        m_task = &TaskScheduler->AddTask([this, work = std::forward<Function>(work)] {
            const Prof::Zone zone("sound");
            work();
            m_busy.store(false, std::memory_order_release);
        });
    }

    void wait() const
    {
        while (busy())
            TaskScheduler->Wait(*m_task);
    }

private:
    std::atomic_bool m_busy{};
    Task* m_task{};
};
