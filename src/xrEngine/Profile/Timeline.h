// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the threads and the card did between two moments, made of the recorded events (xrCore/Prof.h).
#pragma once

#include "History.h"

#include "xrCore/Prof.h"

namespace xray::profile
{
struct Bar
{
    pcstr name;
    u64 from, to;
    u32 depth;
};

struct Track
{
    xr_string thread;
    xr_vector<Bar> bars; // in the order in which they began
    u32 depth;           // of the deepest one, and one more
};

// The zones that lie between the two moments, wholly or in part. One that has not ended is taken to last to the end.
[[nodiscard]] xr_vector<Track> tracks(std::span<const Prof::Lane> lanes, u64 from, u64 to);

// A name's share of the time between two moments: with what lies within it, without that, and the longest single one.
struct Sum
{
    pcstr name;
    u32 count;
    u64 whole, own, longest;
};

// The largest own time first.
[[nodiscard]] xr_vector<Sum> sums(std::span<const Track> tracks, u64 from, u64 to);

struct Capture
{
    struct Drawn
    {
        u64 from; // where the frame began for the program: the card's own clock is another one
        xr_vector<Pass> passes;
    };

    u64 from{}, to{};
    xr_vector<Frame> frames;
    xr_vector<Track> threads;
    xr_vector<Drawn> card;
};

// Everything that is still known of the frames.
[[nodiscard]] Capture capture(const History& history, std::span<const Frame> frames);

// The file that chrome://tracing, Perfetto and Speedscope open.
[[nodiscard]] xr_string trace_text(const Capture& capture);
} // namespace xray::profile
