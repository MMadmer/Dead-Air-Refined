// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pace of the offline world: the same at any frame rate, owed when a pass is cut short, never more than a round; and
// the time a pass of it takes.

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

namespace
{
// Ten seconds of sixty frames over a world where every tenth object is of a costly class. The time is counted, not
// measured.
struct Passes
{
    static constexpr u32 round = 700, share = 20;
    static constexpr CLASS_ID light = 1, heavy = 2;

    CALifePace pace;
    CALifeCosts costs;
    u32 updated = 0, together = 0;
    float longest = 0;

    Passes(float light_cost, float heavy_cost, float time)
    {
        u32 object = 0;
        for (u32 frame = 0; frame < 600; ++frame)
        {
            const u32 due = pace.due(frame * 1000 / 60, share, round);
            const float limit = time * CALifePace::stretch(due, share);
            float elapsed = 0;
            u32 done = 0, heavies = 0;
            for (; done < due; ++done, ++object)
            {
                const bool costly = object % 10 == 9;
                if (done && !costs.fits(costly ? heavy : light, elapsed, limit))
                    break;
                elapsed += costly ? heavy_cost : light_cost;
                heavies += costly;
                costs.took(costly ? heavy : light, costly ? heavy_cost : light_cost);
            }
            pace.done(done);
            updated += done;
            together = std::max(together, heavies);
            longest = std::max(longest, elapsed);
        }
    }
};
} // namespace

TEST(alife, a_pass_is_bounded_by_its_time)
{
    const u32 all = Passes::share * 600;

    // All of it fits.
    const Passes cheap(.00001f, .00005f, .0005f);
    CHECK(cheap.updated >= all - Passes::share, "%u of %u updated", cheap.updated, all);

    // A share costs three times what a pass has: the pace holds, the passes are stretched.
    const Passes dear(.00005f, .0003f, .0005f);
    CHECK(dear.updated >= all - 5 * Passes::share, "%u of %u updated", dear.updated, all);
    CHECK(dear.longest <= 4 * .0005f + .0003f, "%f s at most", dear.longest);

    // An update that alone takes more than any pass has is joined by no other one of its kind.
    const Passes heavy(.00001f, .004f, .0005f);
    CHECK(heavy.together == 1, "%u costly updates in one pass", heavy.together);
    CHECK(heavy.longest <= .004f + 4 * .0005f, "%f s at most", heavy.longest);
    CHECK(heavy.updated >= 3000, "%u updated", heavy.updated);
}
