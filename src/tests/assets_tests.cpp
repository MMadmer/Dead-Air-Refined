// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The loader every kind of asset goes through (xrAssets): what is needed sooner comes first, a ticket names one work, a frame
// finishes what it has time for, and a store keeps what is used and lets go of the rest.

#include "xrCore/xrCore.h"
#include "xrAssets/Lane.h"
#include "xrAssets/Store.h"

#include "check.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Assets::Lane;
using Assets::Order;
using Assets::Priority;
using Assets::Ticket;

struct Told
{
    std::mutex lock;
    std::string loaded;
    std::string finished;
    std::string gone;
};

struct Letter final : Assets::Work
{
    Told& told;
    char name;
    int steps;
    std::function<void()> while_loading;

    Letter(Told& told, char name, int steps = 1, std::function<void()> while_loading = {})
        : told(told), name(name), steps(steps), while_loading(std::move(while_loading))
    {
    }
    ~Letter() override
    {
        const std::lock_guard guard(told.lock);
        told.gone += name;
    }
    void load() override
    {
        if (while_loading)
            while_loading();
        const std::lock_guard guard(told.lock);
        told.loaded += name;
    }
    bool finish() override
    {
        told.finished += name;
        return --steps == 0;
    }
};

Order order(Priority priority, float need = 0.f) { return {.priority = priority, .need = need}; }

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Until everything has been loaded and finished, or ten seconds.
void drain(Lane& lane)
{
    const tests::Stopwatch watch;
    for (;;)
    {
        lane.pump(1000);
        const Lane::Figures left = lane.figures();
        if (!left.queued && !left.loading && !left.loaded)
            return;
        CHECK(watch.ms() < 10000., "the lane stands with %u queued, %u loading", left.queued, left.loading);
        if (watch.ms() >= 10000.)
            return;
        sleep_ms(1);
    }
}

struct Thing
{
    std::atomic<u32> users{};
    size_t weight{};
    std::string* gone{};
    char name{};
};
struct ThingTraits
{
    static std::atomic<u32>& users(Thing& thing) { return thing.users; }
    static size_t bytes(const Thing& thing) { return thing.weight; }
    static void destroy(Thing* thing)
    {
        if (thing->gone)
            *thing->gone += thing->name;
        delete thing;
    }
};
using Things = Assets::Store<Thing, ThingTraits>;

Thing* make_thing(char name, size_t weight, std::string* gone)
{
    auto* const thing = new Thing;
    thing->name = name;
    thing->weight = weight;
    thing->gone = gone;
    return thing;
}
} // namespace

TEST(assets, what_is_needed_sooner_is_loaded_first)
{
    Told told;
    Lane lane;
    lane.add(std::make_unique<Letter>(told, 'p'), order(Priority::Prefetch));
    lane.add(std::make_unique<Letter>(told, 'v'), order(Priority::Visible, 10.f));
    lane.add(std::make_unique<Letter>(told, 'V'), order(Priority::Visible, 20.f));
    lane.add(std::make_unique<Letter>(told, 'w'), order(Priority::Visible, 10.f));
    lane.add(std::make_unique<Letter>(told, 'a'), order(Priority::Announced));
    lane.add(std::make_unique<Letter>(told, 'm'), order(Priority::Missing));
    lane.add(std::make_unique<Letter>(told, 'b'), order(Priority::Blocking));
    lane.start(1);
    drain(lane);
    CHECK(told.loaded == "bmVvwap", "loaded as %s", told.loaded.c_str());
    CHECK(told.finished.size() == 7 && told.gone.size() == 7);
}

TEST(assets, what_a_loader_has_begun_is_not_read_ahead)
{
    Told told;
    Lane lane;
    std::atomic<int> looked_up{};
    std::atomic<bool> held{}, go{};
    const auto wish = [&looked_up](ReadAhead::Batch&) { ++looked_up; };
    // The job stays at the first wish until it is let go, the others wait for it.
    ReadAhead::add({}, [&](ReadAhead::Batch&) {
        held = true;
        while (!go)
            std::this_thread::yield();
    });
    while (!held)
        std::this_thread::yield();

    const Ticket taken = lane.add(std::make_unique<Letter>(told, 't'), order(Priority::Missing));
    const Ticket waits = lane.add(std::make_unique<Letter>(told, 'w'), order(Priority::Visible));
    lane.read_ahead(taken, wish);
    lane.read_ahead(waits, wish);
    lane.finish_now(taken);
    lane.read_ahead(taken, wish);
    lane.read_ahead({}, wish);
    std::atomic<bool> last{};
    ReadAhead::add({u32(Priority::Derived)}, [&last](ReadAhead::Batch&) { last = true; });
    go = true;
    const tests::Stopwatch watch;
    while (!last && watch.ms() < 10000.)
        std::this_thread::yield();
    const ReadAhead::Pause end;
    CHECK(last && looked_up == 1, "%d", looked_up.load());
    lane.finish_now(waits);
}

TEST(assets, a_need_moves_forward_and_never_back)
{
    Told told;
    Lane lane;
    lane.add(std::make_unique<Letter>(told, 'a'), order(Priority::Announced));
    const Ticket late = lane.add(std::make_unique<Letter>(told, 'l'), order(Priority::Prefetch));
    const Ticket seen = lane.add(std::make_unique<Letter>(told, 's'), order(Priority::Visible, 5.f));
    lane.add(std::make_unique<Letter>(told, 't'), order(Priority::Visible, 3.f));
    CHECK(lane.raise(late, order(Priority::Visible, 9.f)));
    CHECK(lane.raise(seen, order(Priority::Prefetch, 100.f)));
    CHECK(lane.raise(seen, order(Priority::Visible, 1.f)));
    lane.start(1);
    drain(lane);
    CHECK(told.loaded == "lsta", "loaded as %s", told.loaded.c_str());
}

TEST(assets, a_ticket_never_means_another_work)
{
    Told told;
    Lane lane;
    CHECK(!lane.pending({}));
    const Ticket first = lane.add(std::make_unique<Letter>(told, 'f'), {});
    CHECK(lane.pending(first));
    lane.finish_now(first);
    CHECK(told.loaded == "f" && told.finished == "f" && told.gone == "f");
    CHECK(!lane.pending(first) && !lane.raise(first, order(Priority::Blocking)));
    const Ticket second = lane.add(std::make_unique<Letter>(told, 's'), {});
    CHECK(second.place == first.place && !(second == first));
    lane.drop(first);
    lane.finish_now(first);
    CHECK(lane.pending(second) && told.loaded == "f");
}

TEST(assets, what_is_dropped_is_never_finished)
{
    Told told;
    Lane lane;
    int mine = 0, yours = 0;
    lane.drop(lane.add(std::make_unique<Letter>(told, 'q'), {}));
    lane.add(std::make_unique<Letter>(told, 'l'), {.of_level = true});
    lane.add(std::make_unique<Letter>(told, 'm'), {.owner = &mine});
    lane.add(std::make_unique<Letter>(told, 'y'), {.owner = &yours});
    lane.drop_level();
    lane.drop_of(&mine);
    CHECK(told.gone == "qlm" && told.loaded.empty(), "gone %s, loaded %s", told.gone.c_str(), told.loaded.c_str());

    // One that a loader holds is let go of when it comes.
    std::atomic<bool> begun{}, go{};
    const Ticket held = lane.add(std::make_unique<Letter>(told, 'h', 1,
                                     [&]
                                     {
                                         begun = true;
                                         while (!go)
                                             sleep_ms(1);
                                     }),
        order(Priority::Blocking));
    lane.start(1);
    while (!begun)
        sleep_ms(1);
    lane.drop(held);
    CHECK(!lane.pending(held) && told.gone == "qlm");
    go = true;
    drain(lane);
    CHECK(told.finished == "y", "finished %s", told.finished.c_str());
    CHECK(told.loaded == "hy" && told.gone.size() == 5);
}

TEST(assets, a_frame_finishes_as_much_as_it_has_time_for)
{
    Told told;
    Lane lane;
    struct Slow final : Assets::Work
    {
        Told& told;
        int left = 20;
        explicit Slow(Told& told) : told(told) {}
        void load() override {}
        bool finish() override
        {
            const tests::Stopwatch watch;
            while (watch.ms() < 1.)
                ;
            told.finished += '.';
            return --left == 0;
        }
    };
    int owner = 0;
    const Ticket slow = lane.add(std::make_unique<Slow>(told), {.owner = &owner});
    lane.start(1);
    const tests::Stopwatch watch;
    while (!lane.figures().loaded && watch.ms() < 10000.)
        sleep_ms(1);
    CHECK(!lane.pump(3000));
    CHECK(told.finished.size() >= 1 && told.finished.size() <= 4, "%zu steps in 3 ms", told.finished.size());
    CHECK(lane.pending(slow));
    lane.finish_all_of(&owner);
    CHECK(told.finished.size() == 20 && !lane.pending(slow));
    CHECK(lane.pump(0));
}

TEST(assets, who_cannot_wait_loads_what_nobody_began)
{
    Told told;
    Lane lane;
    int batch = 0;
    std::atomic<bool> begun{};
    const Ticket held = lane.add(std::make_unique<Letter>(told, 'h', 1,
                                     [&]
                                     {
                                         begun = true;
                                         sleep_ms(50);
                                     }),
        {.priority = Priority::Blocking, .owner = &batch});
    lane.start(1);
    while (!begun)
        sleep_ms(1);
    lane.add(std::make_unique<Letter>(told, 'a'), {.owner = &batch});
    lane.add(std::make_unique<Letter>(told, 'b'), {.priority = Priority::Visible, .owner = &batch});
    lane.finish_all_of(&batch);
    CHECK(told.loaded == "bah", "loaded as %s", told.loaded.c_str());
    CHECK(told.finished.size() == 3 && !lane.pending(held));
}

TEST(assets, many_threads_ask_and_drop)
{
    struct Counts
    {
        std::atomic<u32> loaded, finished, gone;
    } counts{};
    struct Counted final : Assets::Work
    {
        Counts& counts;
        std::atomic<u32> loads{}, finishes{};
        explicit Counted(Counts& counts) : counts(counts) {}
        ~Counted() override
        {
            CHECK(loads <= 1 && finishes <= loads);
            ++counts.gone;
        }
        void load() override
        {
            ++loads;
            ++counts.loaded;
        }
        bool finish() override
        {
            ++finishes;
            ++counts.finished;
            return true;
        }
    };
    constexpr u32 THREADS = 4, EACH = 5000;
    {
        Lane lane;
        lane.start(4, 2);
        lane.all_at_work(true);
        std::atomic<u32> asking{THREADS};
        std::vector<std::thread> threads;
        for (u32 t = 0; t < THREADS; ++t)
            threads.emplace_back(
                [&, t]
                {
                    tests::Random random{t + 1};
                    std::vector<Ticket> mine;
                    for (u32 i = 0; i < EACH; ++i)
                    {
                        mine.push_back(lane.add(std::make_unique<Counted>(counts), order(Priority(random.below(6)), random(0.f, 9.f))));
                        const Ticket one = mine[random.below(u32(mine.size()))];
                        if (random.below(4) == 0)
                            lane.drop(one);
                        else
                            lane.raise(one, order(Priority::Visible, random(0.f, 9.f)));
                    }
                    --asking;
                });
        while (asking)
            lane.pump(200);
        for (std::thread& thread : threads)
            thread.join();
        drain(lane);
        CHECK(counts.gone == THREADS * EACH, "%u of %u are gone", counts.gone.load(), THREADS * EACH);
        CHECK(counts.finished <= counts.loaded && counts.finished > 0);
        for (u32 i = 0; i < 100; ++i)
            lane.add(std::make_unique<Counted>(counts), {});
    }
    CHECK(counts.gone == THREADS * EACH + 100, "a lane that ends leaves nothing");
}

TEST(assets, what_may_be_needed_leaves_a_loader_for_what_is)
{
    Told told;
    Lane lane;
    std::atomic<bool> open{};
    std::atomic<u32> at_work{};
    const auto long_one = [&] {
        ++at_work;
        while (!open)
            sleep_ms(1);
    };
    for (char name = 'a'; name < 'd'; ++name)
        lane.add(std::make_unique<Letter>(told, name, 1, long_one), order(Priority::Prefetch));
    lane.start(2);
    const tests::Stopwatch watch;
    while (!at_work && watch.ms() < 10000.)
        sleep_ms(1);
    const Assets::Ticket seen = lane.add(std::make_unique<Letter>(told, 'z'), order(Priority::Visible));
    while (lane.pending(seen) && watch.ms() < 10000.)
    {
        lane.pump(1000);
        sleep_ms(1);
    }
    CHECK(told.finished == "z" && at_work == 1, "%s, %u at work", told.finished.c_str(), at_work.load());
    open = true;
    drain(lane);
    CHECK(told.finished.size() == 4, "%s", told.finished.c_str());
    lane.stop();
}

TEST(assets, what_becomes_urgent_finds_a_loader)
{
    Told told;
    Lane lane;
    std::atomic<bool> begun{}, go{};
    lane.add(std::make_unique<Letter>(told, 'l', 1,
                 [&] {
                     begun = true;
                     const tests::Stopwatch held;
                     while (!go && held.ms() < 10000.)
                         sleep_ms(1);
                 }),
        order(Priority::Prefetch, 9.f));
    lane.start(2);
    const tests::Stopwatch watch;
    while (!begun && watch.ms() < 10000.)
        sleep_ms(1);
    // Only prefetched, it waits for the loader of the other; seen, it is loaded beside it.
    const Ticket second = lane.add(std::make_unique<Letter>(told, 's'), order(Priority::Prefetch));
    sleep_ms(20);
    CHECK(lane.figures().queued == 1);
    CHECK(lane.raise(second, order(Priority::Visible)));
    while (lane.pending(second) && watch.ms() < 10000.)
    {
        lane.pump(1000);
        sleep_ms(1);
    }
    CHECK(told.finished == "s", "%s", told.finished.c_str());
    go = true;
    drain(lane);
    CHECK(told.finished == "sl", "%s", told.finished.c_str());
}

TEST(assets, of_one_need_the_older_stays_the_first)
{
    Told told;
    Lane lane;
    int owner = 0;
    for (char name = 'a'; name < 'd'; ++name)
        lane.add(std::make_unique<Letter>(told, name, 2), {.priority = Priority::Visible, .owner = &owner});
    lane.start(1);
    const tests::Stopwatch watch;
    while (lane.figures().loaded < 3 && watch.ms() < 10000.)
        sleep_ms(1);
    // A frame without time does one step; the next one goes on where it was left.
    for (int frame = 0; frame < 6; ++frame)
        lane.pump(0);
    CHECK(told.finished == "aabbcc", "finished as %s", told.finished.c_str());

    // A request that moves forward keeps its age as well.
    lane.stop();
    told.loaded.clear();
    const Ticket old = lane.add(std::make_unique<Letter>(told, 'o'), order(Priority::Announced));
    lane.add(std::make_unique<Letter>(told, 'n'), order(Priority::Visible));
    lane.raise(old, order(Priority::Visible));
    lane.start(1);
    drain(lane);
    CHECK(told.loaded == "on", "loaded as %s", told.loaded.c_str());
}

TEST(assets, what_is_derived_holds_nothing_back)
{
    Told told;
    Lane lane;
    std::atomic<bool> open{};
    std::atomic<u32> at_work{}, most{};
    const auto long_one = [&] {
        most = std::max(most.load(), ++at_work);
        const tests::Stopwatch held;
        while (!open && held.ms() < 10000.)
            sleep_ms(1);
        --at_work;
    };
    for (char name = 'a'; name < 'm'; ++name)
        lane.add(std::make_unique<Letter>(told, name, 1, long_one), order(Priority::Derived, 1000.f));
    lane.start(1, 1);
    const tests::Stopwatch watch;
    while (!at_work && watch.ms() < 10000.)
        sleep_ms(1);
    CHECK(at_work == 1);
    // The least of what is loaded comes past all of it, by the only loader there is.
    const Ticket step_down = lane.add(std::make_unique<Letter>(told, 'z'), order(Priority::Prefetch));
    while (lane.pending(step_down) && watch.ms() < 10000.)
    {
        lane.pump(1000);
        sleep_ms(1);
    }
    CHECK(told.finished == "z", "%s", told.finished.c_str());
    open = true;
    drain(lane);
    CHECK(told.finished.size() == 13 && most == 1, "%zu finished, %u at once", told.finished.size(), most.load());
}

TEST(assets, a_pause_waits_for_the_loaders_and_holds_them)
{
    Told told;
    Lane lane;
    lane.start(3);
    std::atomic<u32> at_work{};
    const auto slow = [&at_work] {
        ++at_work;
        sleep_ms(5);
        --at_work;
    };
    for (char name = 'a'; name < 'k'; ++name)
        lane.add(std::make_unique<Letter>(told, name, 1, slow), order(Priority::Announced));
    sleep_ms(2);
    {
        const Lane::Pause pause(lane);
        CHECK(!at_work);
        const u32 left = lane.figures().queued;
        const Assets::Ticket needed = lane.add(std::make_unique<Letter>(told, 'z'), order(Priority::Blocking));
        lane.finish_now(needed);
        CHECK(told.finished.find('z') != std::string::npos, "the one that pauses loads what it needs");
        sleep_ms(15);
        CHECK(lane.figures().queued == left && !at_work, "%u of %u queued", lane.figures().queued, left);
    }
    drain(lane);
    CHECK(told.finished.size() == 11, "%s", told.finished.c_str());
    lane.stop();
}

TEST(assets, a_thing_asked_for_at_once_is_made_once)
{
    Things things;
    std::atomic<u32> made{};
    std::vector<std::thread> threads;
    std::vector<Thing*> got(8);
    for (size_t i = 0; i < got.size(); ++i)
        threads.emplace_back(
            [&, i]
            {
                got[i] = things.take("one",
                    [&]
                    {
                        ++made;
                        sleep_ms(20);
                        return make_thing('1', 10, nullptr);
                    });
            });
    for (std::thread& thread : threads)
        thread.join();
    CHECK(made == 1, "made %u times", made.load());
    for (const Thing* one : got)
        CHECK(one && one == got[0]);
    CHECK(got[0]->users == 8 && things.bytes() == 10);
    got[0]->users = 0;

    // What could not be made is asked for again.
    CHECK(!things.find("none"));
    CHECK(!things.take("none", []() -> Thing* { return nullptr; }));
    Thing* const later = things.take("none", [] { return make_thing('n', 1, nullptr); });
    CHECK(later && later->users == 1);
    later->users = 0;
}

TEST(assets, what_nobody_uses_goes_when_its_room_is_needed)
{
    std::string gone;
    Things things;
    const auto put = [&](pcstr name) { return things.take(name, [&] { return make_thing(name[0], 100, &gone); }); };
    Thing* const a = put("a");
    Thing* const b = put("b");
    Thing* const c = put("c");
    CHECK(things.bytes() == 300);
    b->users = 0;
    CHECK(things.sweep(1000, 0, 0) == 0 && gone.empty(), "the first look only finds it unused");
    c->users = 0;
    CHECK(things.sweep(2000, 0, 5000) == 0);
    CHECK(things.sweep(9000, 300, 5000) == 0, "there is room for all");
    CHECK(things.sweep(9000, 200, 5000) == 1 && gone == "b", "gone: %s", gone.c_str());
    CHECK(things.sweep(9000, 0, 5000) == 1 && gone == "bc", "one in use stays: %s", gone.c_str());

    // One that found a user meanwhile starts anew.
    a->users = 0;
    things.sweep(10000, 0, 5000);
    CHECK(things.find("a") == a);
    a->users = 0;
    CHECK(things.sweep(20000, 0, 5000) == 0 && gone == "bc");

    std::string names;
    put("d");
    things.for_each([&](const shared_str& name, const Thing&) { names += name.c_str(); });
    CHECK(names == "ad", "%s", names.c_str());
    CHECK(things.drop_unused([](const shared_str&, const Thing&) { return true; }) == 1 && gone == "bca");
    Thing* const d = things.find("d");
    CHECK(things.bytes() == 100);
    d->users = 0;
}
