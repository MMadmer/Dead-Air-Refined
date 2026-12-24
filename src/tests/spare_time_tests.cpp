// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a frame has to spare: told by what the frames before it waited, never more than they did.
#include "xrEngine/Frame/SpareTime.h"

#include "check.h"

namespace
{
// Frames that wait this long, less what is done instead, and take all they are offered up to a limit. What the last was
// offered.
u32 frames(xray::frame::SpareTime& time, int count, u32 waits, u32 wanted)
{
    u32 offered = 0, taken = 0;
    for (int i = 0; i < count; ++i)
    {
        time.waited(s64(waits > taken ? waits - taken : 0) * 1000);
        time.frame_ends();
        offered = time.microseconds();
        taken = std::min(offered, wanted);
        time.use(taken);
    }
    return offered;
}
} // namespace

TEST(spare_time, half_of_what_the_frames_wait)
{
    xray::frame::SpareTime time;
    CHECK(!time.microseconds());
    CHECK(!frames(time, 1, 4000, 1000)); // one frame tells nothing
    CHECK(frames(time, 1, 4000, 1000) == 2000);
    CHECK(frames(time, 100, 4000, 1000) == 2000); // and what is done instead of waiting does not make it less
    CHECK(frames(time, 100, 1000, 1000) == 500);
}

TEST(spare_time, frames_that_stop_waiting_stop_giving)
{
    xray::frame::SpareTime time;
    frames(time, 10, 4000, 1000);
    CHECK(frames(time, 2, 0, 1000) <= 500);
    CHECK(!frames(time, 12, 0, 1000));
    time.waited(20'000'000); // a load
    time.frame_ends();
    CHECK(!time.microseconds());
}
