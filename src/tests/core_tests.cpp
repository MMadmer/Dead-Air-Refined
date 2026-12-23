// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "check.h"

TEST(core, task_manager_runs_every_index_once)
{
    xr_vector<std::atomic<u32>> hits(100000);
    TaskScheduler->ForEachIndex(u32(hits.size()), [&](u32 i) { ++hits[i]; });
    u32 wrong = 0;
    for (const auto& h : hits)
        wrong += h != 1;
    CHECK(!wrong, "%u of %zu", wrong, hits.size());
}
