// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"

#include "xrCore/Threading/TaskManager.hpp"

#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/JobSystemWithBarrier.h>

namespace Solver
{
// The jobs of a step on the engine's tasks.
class Jobs final : public JPH::JobSystemWithBarrier
{
public:
    Jobs();

    // Runs a step. Its jobs are parts of one task: run comes back once none of them is left, so nothing outlives the
    // step. Without other threads, and outside of a step, whoever waits for a job runs it.
    template <typename Step>
    void run(const Step& step)
    {
        if (GetMaxConcurrency() < 2)
        {
            step();
            return;
        }
        TaskScheduler->Wait(TaskScheduler->AddTask("physics: step", [this, &step](const TaskHandle self) {
            m_step = self;
            step();
        }));
        m_step = {};
    }

    int GetMaxConcurrency() const override;
    JobHandle CreateJob(const char* name, JPH::ColorArg color, const JobFunction& function, JPH::uint32 dependencies) override;
    void CreateJobs(const char* name, JPH::ColorArg color, const JobFunction& function, JobHandle* jobs, JPH::uint32 count,
        JPH::uint32 dependencies) override;

protected:
    void QueueJob(Job* job) override;
    void QueueJobs(Job** jobs, JPH::uint count) override;
    void FreeJob(Job* job) override;

private:
    JPH::FixedSizeFreeList<Job> m_jobs;
    TaskHandle m_step;

    Job* make(const char* name, JPH::ColorArg color, const JobFunction& function, JPH::uint32 dependencies);
};
} // namespace Solver
