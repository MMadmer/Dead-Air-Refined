// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Timeline.h"

#include "xrCore/Cpu.h"

#include <algorithm>
#include <string_view>
#include <unordered_map>

namespace xray::profile
{
namespace
{
u64 shared(const Bar& bar, const u64 from, const u64 to)
{
    const u64 begin = std::max(bar.from, from), end = std::min(bar.to, to);
    return end > begin ? end - begin : 0;
}

void add_text(xr_string& to, const pcstr text)
{
    to += '"';
    for (pcstr c = text ? text : ""; *c; ++c)
    {
        if (*c == '"' || *c == '\\')
            to += '\\';
        // The file is UTF-8, a name may be of any code page.
        to += u8(*c) < 0x20 || u8(*c) > 0x7e ? '?' : *c;
    }
    to += '"';
}
} // namespace

xr_vector<Track> tracks(const std::span<const Prof::Lane> lanes, const u64 from, const u64 to)
{
    xr_vector<Track> tracks;
    xr_vector<size_t> open;
    for (const Prof::Lane& lane : lanes)
    {
        // The zones whose beginning is no longer known are the outermost ones.
        u32 lost = 0;
        for (u32 inside = 0; const Prof::Event& event : lane.events)
        {
            if (event.zone)
                ++inside;
            else if (inside)
                --inside;
            else
                ++lost;
        }

        Track track{lane.thread, {}, 0};
        open.clear();
        for (const Prof::Event& event : lane.events)
        {
            if (event.zone)
            {
                open.push_back(track.bars.size());
                track.bars.push_back({event.zone, event.at, to, lost + u32(open.size() - 1)});
            }
            else if (!open.empty())
            {
                track.bars[open.back()].to = event.at;
                open.pop_back();
            }
            else
                --lost;
        }
        std::erase_if(track.bars, [=](const Bar& bar) { return bar.to < from || bar.from > to; });
        if (track.bars.empty())
            continue;
        for (const Bar& bar : track.bars)
            track.depth = std::max(track.depth, bar.depth + 1);
        tracks.push_back(std::move(track));
    }
    return tracks;
}

xr_vector<Sum> sums(const std::span<const Track> tracks, const u64 from, const u64 to)
{
    std::unordered_map<std::string_view, size_t> places;
    xr_vector<Sum> sums;
    struct Outer
    {
        size_t sum;
        u32 depth;
    };
    xr_vector<Outer> outer;
    for (const Track& track : tracks)
    {
        outer.clear();
        for (const Bar& bar : track.bars)
        {
            const u64 time = shared(bar, from, to);
            if (!time)
                continue;
            while (!outer.empty() && outer.back().depth >= bar.depth)
                outer.pop_back();
            if (!outer.empty())
                sums[outer.back().sum].own -= time;

            const auto [place, first] = places.try_emplace(bar.name, sums.size());
            if (first)
                sums.push_back({bar.name});
            Sum& sum = sums[place->second];
            ++sum.count;
            sum.own += time;
            sum.longest = std::max(sum.longest, time);
            // One within another of the same name is a part of it.
            if (std::none_of(outer.begin(), outer.end(), [&](const Outer& it) { return it.sum == place->second; }))
                sum.whole += time;
            outer.push_back({place->second, bar.depth});
        }
    }
    std::sort(sums.begin(), sums.end(), [](const Sum& a, const Sum& b) { return a.own > b.own; });
    return sums;
}

Capture capture(const History& history, const std::span<const Frame> frames)
{
    Capture capture;
    if (frames.empty())
        return capture;
    capture.from = frames.front().from;
    capture.to = frames.back().to;
    capture.frames.assign(frames.begin(), frames.end());

    // The zones that were begun before are looked for in the time of ten frames.
    xr_vector<Prof::Lane> lanes;
    Prof::read(capture.from - std::min(capture.from, CPU::qpc_freq / 5), capture.to, lanes);
    capture.threads = tracks(lanes, capture.from, capture.to);
    for (const Frame& frame : frames)
    {
        const std::span<const Pass> passes = history.passes(frame.number);
        if (!passes.empty())
            capture.card.push_back({frame.from, {passes.begin(), passes.end()}});
    }
    return capture;
}

xr_string trace_text(const Capture& capture)
{
    const double to_us = 1e6 / double(CPU::qpc_freq);
    const auto us = [&](const u64 at) { return double(s64(at - capture.from)) * to_us; };
    xr_string text = "{\"displayTimeUnit\":\"ms\",\"traceEvents\":[";
    string256 line;
    bool first = true;
    const auto add = [&](const u32 track, const pcstr name, const double from, const double length) {
        text += first ? "\n{\"name\":" : ",\n{\"name\":";
        first = false;
        add_text(text, name);
        xr_sprintf(line, ",\"ph\":\"X\",\"pid\":1,\"tid\":%u,\"ts\":%.1f,\"dur\":%.1f}", track, from, std::max(length, 0.1));
        text += line;
    };
    const auto name_track = [&](const u32 track, const pcstr name) {
        text += first ? "\n" : ",\n";
        first = false;
        xr_sprintf(line, "{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":1,\"tid\":%u,\"args\":{\"name\":", track);
        text += line;
        add_text(text, name);
        text += "}}";
    };

    name_track(0, "Frames");
    for (const Frame& frame : capture.frames)
    {
        string32 name;
        xr_sprintf(name, "frame %u", frame.number);
        add(0, name, us(frame.from), us(frame.to) - us(frame.from));
    }
    name_track(1, "The card, each frame from the program's start of it");
    for (const Capture::Drawn& drawn : capture.card)
    {
        for (const Pass& pass : drawn.passes)
            add(1, pass.name, us(drawn.from) + pass.from * 1e3, (pass.to - pass.from) * 1e3);
    }
    u32 track = 2;
    for (const Track& thread : capture.threads)
    {
        name_track(track, thread.thread.empty() ? "a thread" : thread.thread.c_str());
        for (const Bar& bar : thread.bars)
        {
            const u64 from = std::max(bar.from, capture.from), to = std::min(bar.to, capture.to);
            add(track, bar.name, us(from), us(to) - us(from));
        }
        ++track;
    }
    text += "\n]}\n";
    return text;
}
} // namespace xray::profile
