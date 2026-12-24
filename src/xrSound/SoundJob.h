// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/Threading/TaskManager.hpp"

// A job of the background of one owner, one at a time: whoever starts it is the one to ask and to wait.
class SoundJob final : Noncopyable
{
public:
    // Where the output is made rather than heard, all is done on the spot: what comes out never depends on a thread.
    static inline bool on_the_spot = false;

    ~SoundJob() { wait(); }

    [[nodiscard]] bool busy() const { return m_job && !TaskScheduler->IsFinished(m_job); }

    template <typename Function>
    void start(const JobPriority priority, const pcstr name, Function&& work)
    {
        VERIFY(!busy());
        if (on_the_spot)
            work();
        else
            m_job = TaskScheduler->AddJob(priority, name, std::forward<Function>(work));
    }

    void wait() const
    {
        if (m_job)
            TaskScheduler->Wait(m_job);
    }

private:
    TaskHandle m_job;
};
