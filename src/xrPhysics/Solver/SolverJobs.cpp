// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverJobs.h"

#include <Jolt/Physics/PhysicsSettings.h>

#include <thread>

namespace Solver
{
Jobs::Jobs()
{
    Init(JPH::cMaxPhysicsBarriers);
    m_jobs.Init(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsJobs);
}

int Jobs::GetMaxConcurrency() const { return TaskScheduler ? int(TaskScheduler->GetWorkersCount()) : 1; }

JPH::JobSystem::JobHandle Jobs::CreateJob(
    const char* name, JPH::ColorArg color, const JobFunction& function, JPH::uint32 dependencies)
{
    Job* const job = make(name, color, function, dependencies);
    JobHandle handle(job); // before it is queued: it may be over at once
    if (!dependencies)
        QueueJob(job);
    return handle;
}

void Jobs::CreateJobs(const char* name, JPH::ColorArg color, const JobFunction& function, JobHandle* jobs, JPH::uint32 count,
    JPH::uint32 dependencies)
{
    for (JPH::uint32 i = 0; i < count; ++i)
        jobs[i] = JobHandle(make(name, color, function, dependencies));
    if (!dependencies)
        QueueJobs(reinterpret_cast<Job**>(jobs), count); // a handle is a pointer to its job
}

JPH::JobSystem::Job* Jobs::make(const char* name, JPH::ColorArg color, const JobFunction& function, JPH::uint32 dependencies)
{
    for (;;)
    {
        const JPH::uint32 index = m_jobs.ConstructObject(name, color, this, function, dependencies);
        if (index != m_jobs.cInvalidObjectIndex)
            return &m_jobs.Get(index);
        std::this_thread::yield();
    }
}

void Jobs::QueueJob(Job* job)
{
    if (m_step == TaskHandle{})
        return;
    job->AddRef();
    TaskScheduler->AddTask("physics: job", m_step, [job] {
        job->Execute();
        job->Release();
    });
}

void Jobs::QueueJobs(Job** jobs, JPH::uint count)
{
    for (JPH::uint i = 0; i < count; ++i)
        QueueJob(jobs[i]);
}

void Jobs::FreeJob(Job* job) { m_jobs.DestructObject(job); }
} // namespace Solver
