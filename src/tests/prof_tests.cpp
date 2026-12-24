// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The profiler's ring, its bars, sums and traces (xrEngine/Profile/Timeline.h): whole events alone, whatever is cut off.

#include "xrCore/xrCore.h"
#include "xrCore/Cpu.h"

#include "xrEngine/Profile/Timeline.h"

#include "check.h"

#include <algorithm>
#include <thread>

namespace
{
using namespace xray::profile;
using Prof::Event;
using Prof::Lane;

struct Recording
{
    Recording() { Prof::record(true); }
    ~Recording() { Prof::record(false); }
};

// The lane that has a zone of that name.
const Lane* lane_with(const xr_vector<Lane>& lanes, const pcstr zone)
{
    const auto it = std::ranges::find_if(lanes, [zone](const Lane& lane) {
        return std::ranges::any_of(lane.events, [zone](const Event& event) { return event.zone == zone; });
    });
    return it != lanes.end() ? &*it : nullptr;
}

constexpr pcstr outer = "outer", inner = "inner", other = "other";

struct Worker
{
    virtual ~Worker() = default;
};

struct Digger final : Worker
{
};
} // namespace

TEST(prof, zones_are_written_only_while_something_records)
{
    const u64 from = CPU::QPC();
    {
        const Prof::Zone zone(outer);
    }
    {
        // One that began before the recording ends outside it as well.
        const Prof::Zone zone(outer);
        const Recording recording;
    }
    xr_vector<Lane> lanes;
    Prof::read(from, CPU::QPC(), lanes);
    CHECK(!lane_with(lanes, outer));

    {
        const Recording recording;
        const Prof::Zone one(outer);
        const Prof::Zone two("kind", "name");
        CHECK(Prof::keep("kind", "name") == Prof::keep("kind", "name"));
    }
    Prof::read(from, CPU::QPC(), lanes);
    const Lane* lane = lane_with(lanes, outer);
    CHECK(lane);
    if (!lane)
        return;
    CHECK(lane->events.size() == 4);
    CHECK(lane->events[0].zone == outer && xr_strcmp(lane->events[1].zone, "kind name") == 0);
    CHECK(!lane->events[2].zone && !lane->events[3].zone);
}

TEST(prof, the_zone_of_an_object_has_the_name_of_its_class)
{
    const Digger digger;
    const Worker& worker = digger;

    const u64 from = CPU::QPC();
    {
        const Recording recording;
        const Prof::Zone zone(worker);
    }
    xr_vector<Lane> lanes;
    Prof::read(from, CPU::QPC(), lanes);
    CHECK(lane_with(lanes, Prof::name_of(typeid(Digger))));
    CHECK(!lane_with(lanes, Prof::name_of(typeid(Worker))));
}

TEST(prof, a_ring_that_wraps_keeps_the_last_and_whole_events)
{
    constexpr size_t threads = 6;
    constexpr u32 zones = 200'000; // three times what a ring keeps
    static constexpr pcstr names[threads][2]{
        {"a0", "a1"}, {"b0", "b1"}, {"c0", "c1"}, {"d0", "d1"}, {"e0", "e1"}, {"f0", "f1"}};

    // Every event a reader sees must be of the thread, in its order and in the order of time.
    const auto check_lane = [](const Lane& lane) {
        const auto first = std::ranges::find_if(lane.events, [](const Event& event) { return event.zone; });
        if (first == lane.events.end())
            return true;
        const auto own = std::ranges::find_if(names, [&](const auto& pair) { return first->zone == pair[0] || first->zone == pair[1]; });
        if (own == std::end(names))
            return true; // another test's
        for (size_t i = first - lane.events.begin(), step = first->zone == (*own)[0] ? 0 : 1; i < lane.events.size(); ++i, ++step)
        {
            const pcstr expected = step % 4 < 2 ? (*own)[step % 4] : nullptr;
            if (lane.events[i].zone != expected || (i && lane.events[i].at < lane.events[i - 1].at))
                return false;
        }
        return true;
    };

    const Recording recording;
    const u64 from = CPU::QPC();
    std::atomic<size_t> running{threads};
    std::atomic<bool> read_all{};
    xr_vector<std::thread> writers;
    for (const auto& pair : names)
    {
        writers.emplace_back([&] {
            for (u32 i = 0; i < zones; ++i)
            {
                const Prof::Zone whole(pair[0]);
                const Prof::Zone part(pair[1]);
            }
            --running;
            // A thread that ends gives its ring to the next one.
            while (!read_all)
                std::this_thread::yield();
        });
    }
    xr_vector<Lane> lanes;
    bool whole = true;
    while (running)
    {
        Prof::read(from, CPU::QPC(), lanes);
        whole &= std::ranges::all_of(lanes, check_lane);
    }
    CHECK(whole);
    Prof::read(from, CPU::QPC(), lanes);
    CHECK(std::ranges::all_of(lanes, check_lane));
    for (const auto& pair : names)
    {
        const Lane* lane = lane_with(lanes, pair[0]);
        CHECK(lane && lane->events.size() > 100'000 && !lane->events.back().zone);
    }
    read_all = true;
    for (std::thread& writer : writers)
        writer.join();
}

// The scheduler alone has 62 threads on a processor of 32.
TEST(prof, no_thread_is_left_out)
{
    constexpr size_t threads = 100;
    static constexpr pcstr crowd = "crowd";
    const Recording recording;
    const u64 from = CPU::QPC();
    std::atomic<size_t> written{};
    std::atomic<bool> read_all{};
    xr_vector<std::thread> writers;
    for (size_t i = 0; i < threads; ++i)
    {
        writers.emplace_back([&] {
            {
                const Prof::Zone zone(crowd);
            }
            ++written;
            while (!read_all)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
    }
    while (written < threads)
        std::this_thread::yield();
    xr_vector<Lane> lanes;
    Prof::read(from, CPU::QPC(), lanes);
    const auto wrote = [](const Lane& lane) { return std::ranges::contains(lane.events, crowd, &Event::zone); };
    const size_t found = std::ranges::count_if(lanes, wrote);
    CHECK(found == threads, "%zu of %zu", found, threads);
    read_all = true;
    for (std::thread& writer : writers)
        writer.join();
}

TEST(prof, zones_become_bars_whatever_end_is_missing)
{
    const xr_vector<Lane> lanes{
        {"whole", {{10, outer}, {12, inner}, {14, nullptr}, {15, inner}, {18, nullptr}, {20, nullptr}}},
        // The beginning of the outer one is not known any more, the last one has not ended.
        {"cut", {{11, inner}, {13, nullptr}, {16, nullptr}, {17, other}}},
        {"aside", {{1, other}, {2, nullptr}}},
    };
    const xr_vector<Track> made = tracks(lanes, 10, 30);
    CHECK(made.size() == 2);
    if (made.size() != 2)
        return;

    const Track& whole = made[0];
    CHECK(whole.thread == "whole" && whole.depth == 2 && whole.bars.size() == 3);
    CHECK(whole.bars[0].from == 10 && whole.bars[0].to == 20 && whole.bars[0].depth == 0);
    CHECK(whole.bars[1].to == 14 && whole.bars[2].from == 15 && whole.bars[2].depth == 1);

    const Track& cut = made[1];
    CHECK(cut.bars.size() == 2);
    CHECK(cut.bars[0].depth == 1 && cut.bars[0].to == 13);
    CHECK(cut.bars[1].depth == 0 && cut.bars[1].to == 30);
}

TEST(prof, the_sums_tell_the_whole_from_its_own)
{
    const xr_vector<Lane> lanes{
        {"one", {{0, outer}, {10, inner}, {30, nullptr}, {40, inner}, {45, inner}, {50, nullptr}, {60, nullptr}, {100, nullptr}}}};
    const xr_vector<Track> made = tracks(lanes, 0, 200);
    const xr_vector<Sum> made_sums = sums(made, 0, 200);
    CHECK(made_sums.size() == 2);
    if (made_sums.size() != 2)
        return;
    CHECK(made_sums[0].name == outer && made_sums[0].whole == 100 && made_sums[0].own == 60 && made_sums[0].count == 1);
    // The one within another of its name counts, and its time counts once.
    CHECK(made_sums[1].count == 3 && made_sums[1].whole == 40 && made_sums[1].own == 40 && made_sums[1].longest == 20);

    // Only what lies between the two moments.
    const xr_vector<Sum> part = sums(made, 20, 50);
    const auto it = std::ranges::find(part, inner, &Sum::name);
    CHECK(it != part.end() && it->whole == 20);
}

TEST(prof, a_trace_has_every_frame_thread_and_pass)
{
    History history;
    for (u32 number = 1; number <= 4; ++number)
        history.frame_begins(number);
    const Pass passes[]{{"frame", 0.f, 5.f, 0}, {"shadows \"near\"", 1.f, 2.f, 1}};
    history.frame_drawn(2, passes);

    const xr_vector<Frame> frames = history.frames();
    CHECK(frames.size() == 3 && frames.front().number == 1 && frames.back().number == 3);
    CHECK(frames.front().to == frames[1].from);
    CHECK(history.passes(2).size() == 2 && history.passes(3).empty());

    Capture made = capture(history, frames);
    CHECK(made.card.size() == 1 && made.card[0].from == frames[1].from);
    made.threads = {{"main", {{outer, made.from, made.to, 0}}, 1}};
    const xr_string text = trace_text(made);
    CHECK(std::ranges::count(text, '{') == std::ranges::count(text, '}'));
    CHECK(text.find("\"shadows \\\"near\\\"\"") != xr_string::npos);
    size_t events = 0;
    for (size_t at = 0; (at = text.find("\"ph\":\"X\"", at)) != xr_string::npos; ++at)
        ++events;
    CHECK(events == 3 + 2 + 1);
}

TEST(prof, the_history_keeps_the_last_frames)
{
    History history;
    CHECK(history.frames().empty());
    for (u32 number = 1; number <= 5000; ++number)
        history.frame_begins(number);
    const xr_vector<Frame> frames = history.frames();
    CHECK(frames.size() >= 600);
    CHECK(frames.back().number == 4999);
    for (size_t i = 1; i < frames.size(); ++i)
        CHECK(frames[i].number == frames[i - 1].number + 1 && frames[i].from == frames[i - 1].to);
}
