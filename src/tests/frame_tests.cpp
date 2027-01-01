// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The frame's schedule (xrEngine/Frame): the systems run by phase in the order of their table, the queues and the call lists hold
// when what they run changes them.

#include "xrCore/xrCore.h"

#include "xrEngine/EngineAPI.h"
#include "xrEngine/Frame/CallList.h"
#include "xrEngine/Frame/FrameSystems.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/FrameShare.h"
#include "xrEngine/IdMarks.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <thread>
#include <utility>

namespace
{
using namespace xray::frame;

xr_string told;

template <char Name>
void tell()
{
    told += Name;
}

bool refused_over(const xr_string& refusal, pcstr word) { return refusal.find(word) != xr_string::npos; }
} // namespace

TEST(frame, id_marks_are_taken_once_and_in_order)
{
    IdMarks<0xffff> marks;
    for (const size_t id : {size_t(65534), size_t(0), size_t(64), size_t(63), size_t(700), size_t(64)})
        marks.mark(id);
    marks.unmark(700);

    xr_vector<size_t> taken;
    marks.take([&](const size_t id)
    {
        taken.push_back(id);
        if (id == 63)
            marks.mark(5);
    });
    CHECK(taken == xr_vector<size_t>({0, 63, 64, 65534}));

    // what was marked during a taking waits for the next one
    taken.clear();
    marks.take([&](const size_t id) { taken.push_back(id); });
    CHECK(taken == xr_vector<size_t>({5}));
}

TEST(frame, id_marks_are_followed_round_and_round)
{
    IdMarks<0xffff> marks;
    for (const size_t id : {size_t(3), size_t(5), size_t(63), size_t(64), size_t(65534)})
        marks.mark(id);

    xr_vector<size_t> met;
    const auto meet = [&](const size_t id) { met.push_back(id); };
    size_t last = marks.follow(3, 2, meet);
    CHECK(met == xr_vector<size_t>({5, 63}) && last == 63);

    // one that comes or goes shifts nobody's turn
    marks.unmark(63);
    marks.mark(4);
    met.clear();
    last = marks.follow(last, 3, meet);
    CHECK(met == xr_vector<size_t>({64, 65534, 3}) && last == 3);

    // none is met twice, however many are asked for
    met.clear();
    last = marks.follow(last, 100, meet);
    CHECK(met == xr_vector<size_t>({4, 5, 64, 65534, 3}) && last == 3);

    CHECK(marks.follow(last, 0, meet) == 3 && met.size() == 5);
    const IdMarks<0xffff> none;
    CHECK(none.follow(700, 5, meet) == 700 && met.size() == 5);
}

TEST(frame, id_marks_of_many_threads_are_all_there)
{
    IdMarks<4096> marks;
    xr_vector<std::thread> threads;
    for (size_t first = 0; first < 4; ++first)
        threads.emplace_back([&marks, first]
        {
            for (size_t id = first; id < 4096; id += 3)
                marks.mark(id);
        });
    for (std::thread& thread : threads)
        thread.join();

    size_t expected = 0;
    bool ordered = true;
    marks.take([&](const size_t id) { ordered &= id == expected++; });
    CHECK(ordered && expected == 4096);
}

TEST(frame, a_share_holds_as_many_as_the_last_ones_let_it)
{
    FrameShare share{ 1.f };
    share.took(0.5f, 2);
    CHECK(share.of(100) == 4 && share.of(3) == 3 && share.of(0) == 0);

    // a dear one is believed at once, and one goes whatever it costs
    share.took(8.f, 1);
    CHECK(share.of(100) == 1);

    // cheap ones have the share filled again step by step
    xr_vector<size_t> counts;
    for (int frame = 0; frame < 6; ++frame)
    {
        share.took(0.25f, 1);
        counts.push_back(share.of(100));
    }
    CHECK(counts == xr_vector<size_t>({1, 1, 1, 2, 4, 4}));
}

TEST(frame, systems_run_by_phase_then_by_table)
{
    constexpr System first[]{
        {"tail", Phase::Schedule, &tell<'d'>, 0, 0, "thinking"},
        {"last", Phase::End, &tell<'f'>},
        {"early", Phase::Schedule, &tell<'b'>},
    };
    constexpr System second[]{
        {"thinking", Phase::Schedule, &tell<'c'>},
        {"clock", Phase::Input, &tell<'a'>},
        {"objects", Phase::Objects, &tell<'e'>},
    };
    const std::array tables{Table{first}, Table{second}};
    Schedule schedule;
    CHECK(schedule.build(tables).empty());

    told.clear();
    schedule.run(Phase::Input, Phase::End);
    CHECK(told == "abcdef", "%s", told.c_str());

    told.clear();
    schedule.run(Phase::Schedule);
    CHECK(told == "bcd", "%s", told.c_str());
}

TEST(frame, tables_that_are_no_schedule_are_refused)
{
    const auto refusal = [](const std::span<const System> systems, const std::span<const Overlap> overlaps = {})
    {
        const std::array tables{Table{systems, overlaps}};
        return Schedule().build(tables);
    };
    constexpr auto nothing = &tell<' '>;

    constexpr System twins[]{{"one", Phase::Input, nothing}, {"one", Phase::End, nothing}};
    CHECK(refused_over(refusal(twins), "'one'"));

    constexpr System elsewhere[]{{"one", Phase::Input, nothing}, {"two", Phase::Time, nothing, 0, 0, "one"}};
    CHECK(refused_over(refusal(elsewhere), "'two'"));

    constexpr System ring[]{{"one", Phase::Time, nothing, 0, 0, "two"}, {"two", Phase::Time, nothing, 0, 0, "one"}};
    CHECK(refused_over(refusal(ring), "'one'"));

    constexpr System meeting[]{
        {"picture", Phase::Render, nothing, Data::Objects, Data::Poses},
        {"sight", Phase::Beside, nothing, Data::Objects | Data::Poses, Data::Minds},
    };
    CHECK(refused_over(refusal(meeting), "'picture' and 'sight'"));
    CHECK(refused_over(refusal(meeting), "Poses"));
    CHECK(!refused_over(refusal(meeting), "Objects"));

    constexpr Overlap locked[]{{"picture", "sight", Data::Poses, "a lock"}};
    CHECK(refusal(meeting, locked).empty());
    constexpr Overlap too_much[]{{"picture", "sight", Data::Poses | Data::Minds, "a lock"}};
    CHECK(refused_over(refusal(meeting, too_much), "Minds"));
    constexpr Overlap nobody[]{{"picture", "sound", Data::Poses, "a lock"}};
    CHECK(refused_over(refusal(meeting, nobody), "'sound'"));

    // of one line, one after another
    constexpr System line[]{
        {"one", Phase::Beside, nothing, Data::Map, Data::Minds}, {"two", Phase::Beside, nothing, Data::Minds, Data::Map}};
    CHECK(refusal(line).empty());
}

// What the frame does, and when. A system that moves is moved here too, on purpose.
TEST(frame, the_frame_of_the_game_is_in_order)
{
    const std::array tables{xrGame::FrameTable(), xray::weather::FrameTable(), engine_table()};
    Schedule schedule;
    const xr_string refusal = schedule.build(tables);
    CHECK(refusal.empty(), "%s", refusal.c_str());

    constexpr pcstr expected[]{
        "Input: clock", "Input: input", "Input: answers to the input",
        "Time: seasons", "Time: assets", "Time: renderer", "Time: events", "Time: persistent", "Time: console",
        "Schedule: scheduler", "Schedule: triggers", "Schedule: ambience",
        "Schedule: life", "Schedule: life callbacks",
        "Physics: physics",
        "PostPhysics: player's body", "PostPhysics: movers", "PostPhysics: debris",
        "Objects: world",
        "Camera: last look", "Camera: player", "Camera: photo mode", "Camera: surface contacts", "Camera: bodies in the world",
        "Camera: listener",
        "Interface: level", "Interface: main menu", "Interface: game interface", "Interface: windows", "Interface: loading screen",
        "Interface: editor", "Interface: view", "Interface: particles",
        "Pose: restrictors", "Pose: hands", "Pose: matches", "Pose: poses", "Pose: carried", "Pose: light fixtures",
        "Render: picture",
        "Beside: sight", "Beside: creatures", "Beside: bullets", "Beside: level sounds",
        "Beside: network", "Beside: sound",
        "End: events for mods", "End: paths", "End: air", "End: surfaces", "End: roads", "End: scripts' memory", "End: frame bench", "End: late motion ends",
    };
    const std::span<const Schedule::Entry> entries = schedule.entries();
    CHECK(entries.size() == std::size(expected), "%zu", entries.size());
    for (size_t i = 0; i < std::min(entries.size(), std::size(expected)); ++i)
    {
        const xr_string entry = xr_string(phase_name(entries[i].system.phase)) + ": " + entries[i].system.name;
        CHECK(entry == expected[i], "%s in place of %s", entry.c_str(), expected[i]);
    }
}

namespace
{
struct Listener
{
    char name;
    CallList<Listener>* list{};
    Listener* removes{};
    Listener* adds{};

    static void OnPure(Listener* self)
    {
        told += self->name;
        if (Listener* other = std::exchange(self->removes, nullptr))
            self->list->Remove(other);
        if (Listener* other = std::exchange(self->adds, nullptr))
            self->list->Add(other);
    }
};
} // namespace

TEST(frame, a_call_list_changes_while_it_is_told)
{
    CallList<Listener> list;
    Listener a{'a', &list}, b{'b', &list}, c{'c', &list}, d{'d', &list}, late{'l', &list};
    list.Add(&b);
    list.Add(&c);
    list.Add(&d, -1);
    list.Add(&a, 1);

    const auto call = [&]
    {
        told.clear();
        list.Process();
        return told;
    };
    CHECK(call() == "abcd", "%s", told.c_str());

    a.removes = &c;
    a.adds = &late;
    CHECK(call() == "abdl", "%s", told.c_str());
    CHECK(call() == "abld", "%s", told.c_str());
    CHECK(!list.Holds(&c) && list.Holds(&late));

    b.removes = &b;
    CHECK(call() == "abld", "%s", told.c_str());
    CHECK(call() == "ald", "%s", told.c_str());
    list.Clear();
    CHECK(call().empty());
}

namespace
{
struct Worker
{
    xr_vector<int> done;
    int next{};
    WorkQueue* again{};

    void work() { done.push_back(next++); }
    void rest() { done.push_back(-1); }
    void ask_again()
    {
        ++next;
        again->add<&Worker::work>(this);
    }
};
} // namespace

TEST(frame, a_queue_does_the_work_of_its_frame)
{
    WorkQueue queue{WorkQueue::Order::OneByOne};
    Worker one, two;
    queue.add<&Worker::work>(&one);
    queue.add<&Worker::rest>(&one);
    queue.add<&Worker::work>(&two);
    CHECK(queue.holds<&Worker::rest>(&one) && !queue.holds<&Worker::rest>(&two));
    queue.cancel<&Worker::work>(&two);
    queue.run();
    CHECK(one.done == xr_vector<int>({0, -1}) && two.done.empty());

    // what is asked for during the run waits for the next one
    one.again = &queue;
    queue.add<&Worker::ask_again>(&one);
    queue.run();
    CHECK(one.done.size() == 2 && queue.holds<&Worker::work>(&one));
    queue.run();
    CHECK(one.done == xr_vector<int>({0, -1, 2}));
}

TEST(frame, a_queue_by_key_keeps_the_order_of_a_key)
{
    WorkQueue queue{WorkQueue::Order::ByKey};
    xr_vector<Worker> workers(64);
    for (int i = 0; i < 8; ++i)
    {
        for (Worker& worker : workers)
        {
            if (i == 4)
                queue.add<&Worker::rest>(&worker, &worker);
            else
                queue.add<&Worker::work>(&worker, &worker);
        }
    }
    queue.run();
    size_t whole = 0;
    for (const Worker& worker : workers)
        whole += worker.done == xr_vector<int>({0, 1, 2, 3, -1, 4, 5, 6});
    CHECK(whole == workers.size(), "%zu", whole);
}

namespace
{
struct Sharer
{
    std::array<std::thread::id, 64> threads;
    xr_vector<size_t> order;
    std::mutex lock;

    void work()
    {
        WorkQueue::ForEachPart("test", threads.size(), [this](const size_t index) {
            threads[index] = std::this_thread::get_id();
            std::lock_guard guard(lock);
            order.push_back(index);
        });
    }
};
} // namespace

TEST(frame, a_queue_that_runs_alone_shares_nothing)
{
    for (const WorkQueue::Order kind : {WorkQueue::Order::OneByOne, WorkQueue::Order::ByKey})
    {
        WorkQueue queue{kind};
        Sharer one, two;
        queue.add<&Sharer::work>(&one, &one);
        queue.add<&Sharer::work>(&two, &two);
        queue.run(true);
        for (const Sharer* sharer : {&one, &two})
        {
            CHECK(std::ranges::all_of(sharer->threads, [](const std::thread::id id) { return id == std::this_thread::get_id(); }));
            CHECK(sharer->order.size() == sharer->threads.size() && std::ranges::is_sorted(sharer->order));
        }

        // The next run may share again: every part is done, once.
        one.order.clear();
        queue.add<&Sharer::work>(&one, &one);
        queue.run();
        std::ranges::sort(one.order);
        CHECK(one.order.size() == one.threads.size() && std::ranges::adjacent_find(one.order) == one.order.end());
    }
}
