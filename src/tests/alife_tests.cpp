// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pace of the offline world: the same at any frame rate, owed when a pass is cut short, never more than a round.

#include "xrCore/xrCore.h"
#include "xrGame/alife_pace.h"

#include "check.h"

TEST(alife, the_offline_world_runs_by_the_clock)
{
    for (const u32 rate : {20u, 30u, 60u, 144u, 400u})
    {
        CALifePace pace;
        u32 updated = 0, most = 0;
        for (u32 frame = 0; frame <= 10 * rate; ++frame)
        {
            const u32 due = pace.due(5000 + frame * 1000 / rate, 20, 700);
            pace.done(due);
            updated += due;
            most = std::max(most, due);
        }
        CHECK(updated == 20 + 12000, "%u frames a second: %u objects in ten seconds", rate, updated);
        CHECK(most <= 20 + 1200 / rate, "%u frames a second: %u objects in one", rate, most);
    }
}

TEST(alife, what_a_pass_had_no_time_for_is_owed)
{
    CALifePace pace;
    CHECK(pace.due(0, 20, 700) == 20);
    pace.done(5);
    CHECK(pace.due(0, 20, 700) == 15);
    pace.done(15);
    CHECK(pace.due(1000, 20, 700) == 700);
    pace.done(100);
    CHECK(pace.due(1000, 20, 700) == 600);
    // Fewer objects than are owed: a round of them.
    CHECK(pace.due(1000, 20, 12) == 12);
    pace.done(12);
    CHECK(pace.due(900, 20, 12) == 0); // a clock set back
    CHECK(pace.due(1000, 0, 12) == 0);
    CHECK(pace.due(2000, 20, 0) == 0);
}
