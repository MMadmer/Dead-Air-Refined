// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The graph of a level's loading (xrEngine/Load/LoadGraph.h) without a game: the order of the main line, needs and marks, a
// loading given up or dropped, a table that cannot be run, the report.

#include "xrCore/xrCore.h"

#include "xrEngine/Load/LoadGraph.h"

#include "check.h"

#include <atomic>
#include <chrono>
#include <thread>

namespace
{
using namespace xray::load;

// What was done and said, in the order it happened, from any thread.
struct Diary
{
    std::mutex lock;
    xr_vector<xr_string> lines;

    void note(pcstr what)
    {
        std::lock_guard guard(lock);
        lines.emplace_back(what);
    }
    std::function<void()> noting(pcstr what, u32 milliseconds = 0)
    {
        return [=, this]
        {
            if (milliseconds)
                std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
            note(what);
        };
    }
    Graph::Screen screen()
    {
        return {[this](pcstr title) { note(title); }, [] {}};
    }
    [[nodiscard]] size_t when(pcstr what) const { return size_t(std::ranges::find(lines, what) - lines.begin()); }
    [[nodiscard]] bool has(pcstr what) const { return when(what) < lines.size(); }
    [[nodiscard]] xr_string text() const
    {
        xr_string all;
        for (const xr_string& line : lines)
            all += (all.empty() ? "" : " ") + line;
        return all;
    }
};

bool refused_with(std::initializer_list<Step> steps, pcstr words)
{
    Graph graph;
    graph.begin({});
    for (const Step& step : steps)
        graph.add(step);
    const xr_string refusal = graph.start();
    return !graph.active() && refusal.find(words) != xr_string::npos;
}
} // namespace

TEST(load, the_main_line_keeps_its_order_and_says_its_titles_as_it_comes_to_them)
{
    for (u32 round = 0; round < 20; ++round)
    {
        Diary diary;
        Graph graph;
        graph.begin(diary.screen());
        graph.add({.name = "slow", .lane = Lane::Beside, .work = diary.noting("slow", 5)});
        graph.add({.name = "a", .work = diary.noting("a"), .title = "A"});
        graph.add({.name = "slow is there", .needs = {"slow"}, .title = "SLOW"});
        graph.add({.name = "c", .work = diary.noting("c"), .title = "C"});
        graph.add_after("a", {.name = "b", .work = diary.noting("b")});
        CHECK(graph.start().empty());
        graph.run();
        CHECK(!graph.active());
        std::erase(diary.lines, "slow");
        CHECK(diary.text() == "A a b SLOW C c", "%s", diary.text().c_str());
    }
}

TEST(load, a_step_begins_when_all_it_needs_is_done)
{
    for (u32 round = 0; round < 20; ++round)
    {
        Diary diary;
        Graph graph;
        graph.begin(diary.screen());
        graph.add({.name = "known", .lane = Lane::Mark});
        graph.add({.name = "ground", .needs = {"known"}, .lane = Lane::Beside, .work = diary.noting("ground", 2)});
        graph.add({.name = "models", .needs = {"known"}, .lane = Lane::Beside, .work = diary.noting("models", 1)});
        graph.add({.name = "maps", .needs = {"ground", "models"}, .lane = Lane::Beside, .work = diary.noting("maps")});
        graph.add({.name = "world", .work = [&]
        {
            diary.note("world");
            graph.reach("known");
            graph.reach("known");
            graph.reach("nobody's");
            diary.note("world over");
        }});
        graph.add({.name = "trees", .needs = {"models"}, .work = diary.noting("trees")});
        graph.add({.name = "player", .work = diary.noting("player")});
        CHECK(graph.start().empty());
        graph.run();
        CHECK(diary.lines.size() == 7, "%s", diary.text().c_str());
        CHECK(diary.when("world") == 0);
        CHECK(diary.when("ground") < diary.when("maps") && diary.when("models") < diary.when("maps"));
        CHECK(diary.when("models") < diary.when("trees") && diary.when("world over") < diary.when("trees"));
        CHECK(diary.when("player") == 6, "the last step of the line comes after what nobody needed: %s", diary.text().c_str());
    }
}

TEST(load, a_serial_table_is_done_on_one_thread_in_one_order)
{
    Diary diary;
    Graph graph;
    xr_vector<std::thread::id> threads;
    const auto noting = [&](pcstr what)
    {
        return [&, what]
        {
            threads.push_back(std::this_thread::get_id());
            diary.note(what);
        };
    };
    graph.begin(diary.screen(), true);
    graph.add({.name = "known", .lane = Lane::Mark});
    graph.add({.name = "ground", .needs = {"known"}, .lane = Lane::Beside, .work = noting("ground")});
    graph.add({.name = "maps", .needs = {"ground", "models"}, .lane = Lane::Beside, .work = noting("maps")});
    graph.add({.name = "models", .needs = {"known"}, .lane = Lane::Beside, .work = noting("models")});
    graph.add({.name = "world", .work = [&]
    {
        diary.note("world");
        graph.reach("known");
        diary.note("world over");
    }});
    graph.add({.name = "trees", .needs = {"models"}, .work = noting("trees")});
    graph.add({.name = "player", .work = noting("player")});
    CHECK(graph.start().empty());
    graph.run();
    CHECK(diary.text() == "world world over ground models trees maps player", "%s", diary.text().c_str());
    CHECK(std::ranges::all_of(threads, [](std::thread::id id) { return id == std::this_thread::get_id(); }));
}

TEST(load, the_line_stops_where_the_program_goes_round)
{
    Diary diary;
    Graph graph;
    graph.begin(diary.screen());
    graph.add({.name = "a", .work = diary.noting("a")});
    graph.add({.name = "b", .work = diary.noting("b"), .rest = true});
    graph.add({.name = "c", .work = diary.noting("c"), .rest = true});
    CHECK(graph.start().empty());
    graph.advance();
    CHECK(diary.text() == "a b" && graph.active());
    graph.advance();
    CHECK(diary.text() == "a b c" && !graph.active());
}

TEST(load, a_load_that_is_given_up_goes_straight_to_its_last_step)
{
    Diary diary;
    Graph graph;
    graph.begin(diary.screen());
    graph.add({.name = "under way", .lane = Lane::Beside, .work = diary.noting("under way", 5)});
    graph.add({.name = "known", .lane = Lane::Mark});
    graph.add({.name = "ground", .needs = {"known"}, .lane = Lane::Beside, .work = diary.noting("ground")});
    graph.add({.name = "server", .work = [&]
    {
        // The step beside it has begun, or there is nobody to do it.
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        graph.give_up();
    }});
    graph.add({.name = "level", .needs = {"ground"}, .work = diary.noting("level"), .title = "LEVEL", .rest = true});
    graph.add({.name = "end", .work = diary.noting("end")});
    CHECK(graph.start().empty());
    graph.run();
    CHECK(!diary.has("level") && !diary.has("LEVEL") && !diary.has("ground"), "%s", diary.text().c_str());
    CHECK(diary.lines.back() == "end");
}

TEST(load, a_table_that_is_dropped_leaves_nothing_under_way)
{
    Diary diary;
    Graph graph;
    std::atomic_bool dropping{};
    graph.begin(diary.screen());
    // Ends while the table is being dropped, however busy the machine is; the bound is for a machine with nobody beside.
    graph.add({.name = "under way", .lane = Lane::Beside, .work = [&]
    {
        for (int waited = 0; !dropping && waited < 1000; ++waited)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        diary.note("under way");
    }});
    graph.add({.name = "after it", .needs = {"under way"}, .lane = Lane::Beside, .work = diary.noting("after it")});
    graph.add({.name = "a", .work = [&]
    {
        // The step beside it has begun, or there is nobody to do it.
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        dropping = true;
        graph.drop();
        diary.note("dropped");
    }});
    graph.add({.name = "b", .work = diary.noting("b")});
    CHECK(graph.start().empty());
    graph.run();
    CHECK(!graph.active() && diary.lines.back() == "dropped" && !diary.has("b") && !diary.has("after it"), "%s", diary.text().c_str());
    CHECK(graph.report().empty());

    // The same graph loads the next level.
    diary.lines.clear();
    graph.begin(diary.screen());
    graph.add({.name = "a", .work = diary.noting("a")});
    CHECK(graph.start().empty());
    graph.run();
    CHECK(diary.text() == "a");
}

TEST(load, a_table_that_cannot_be_run_is_refused)
{
    CHECK(refused_with({{.name = "a"}, {.name = "b"}, {.name = "a"}}, "two steps are called 'a'"));
    CHECK(refused_with({{.name = "a", .needs = {"x"}}}, "'a' needs 'x', which is no step"));
    CHECK(refused_with({{.name = "a", .lane = Lane::Beside}}, "no step is on the main line"));
    CHECK(refused_with({{.name = "a", .needs = {"b"}}, {.name = "b"}}, "'a' comes after 'b' comes after 'a'"));
    CHECK(refused_with({{.name = "a", .needs = {"job"}}, {.name = "job", .needs = {"b"}, .lane = Lane::Beside}, {.name = "b"}, {.name = "c"}},
        "'a' comes after 'job' comes after 'b' comes after 'a'"));
    CHECK(refused_with({{.name = "a"}, {.name = "job", .needs = {"a"}, .lane = Lane::Beside}}, "'a' comes after 'job' comes after 'a'"));
}

TEST(load, the_report_tells_the_steps_that_made_the_load_as_long_as_it_was)
{
    Diary diary;
    Graph graph;
    graph.begin(diary.screen());
    graph.add({.name = "known", .lane = Lane::Mark});
    graph.add({.name = "the long one", .needs = {"known"}, .lane = Lane::Beside, .work = diary.noting("the long one", 60)});
    graph.add({.name = "the short one", .needs = {"known"}, .lane = Lane::Beside, .work = diary.noting("the short one", 12)});
    graph.add({.name = "the server", .work = [&]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        graph.reach("known");
    }});
    graph.add({.name = "the level", .needs = {"the long one", "the short one"}, .work = diary.noting("the level", 15)});
    CHECK(graph.start().empty());
    CHECK(graph.report().empty(), "a load under way has nothing to tell yet");
    graph.run();

    const xr_vector<xr_string> lines = graph.report();
    CHECK(lines.size() == 6, "%zu lines", lines.size());
    const xr_string& way = lines.back();
    CHECK(way.find("the server ") < way.find("the long one ") && way.find("the long one ") < way.find("the level "), "%s", way.c_str());
    CHECK(way.find("the short one") == xr_string::npos, "%s", way.c_str());
}
