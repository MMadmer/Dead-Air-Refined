// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pace of the offline world: the same at any frame rate, owed when a pass is cut short, never more than a round; the
// time a pass of it takes; and which objects the player's distance brings online and sends away.

#include "xrCore/xrCore.h"
#include "xrGame/base/alife_pace.h"
#include "xrGame/alife/alife_switch_order.h"

#include <memory>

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
// A minute of the offline world where every tenth object is of a costly class. The simulation's turn of the scheduler
// comes every 265 ms or so, not every frame: 318 objects are due in one, and a pass may take four times its time. The
// time is counted, not measured.
struct OfflinePasses
{
    static constexpr u32 round = 700, share = 20, turn = 265, passes = 227;
    static constexpr u32 all = share + (passes - 1) * turn * 60 * share / 1000;
    static constexpr float time = .0009f, stretched = 4 * time;
    static constexpr CLASS_ID light = 1, heavy = 2;

    CALifePace pace;
    CALifeCosts costs;
    u32 updated = 0, together = 0;
    float longest = 0;

    OfflinePasses(float light_cost, float heavy_cost)
    {
        u32 object = 0;
        for (u32 pass = 0; pass < passes; ++pass)
        {
            const u32 due = pace.due(pass * turn, share, round);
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
    // All that is due fits into the time of a pass.
    const OfflinePasses cheap(.000002f, .000008f);
    CHECK(cheap.updated == cheap.all, "%u of %u updated", cheap.updated, cheap.all);
    CHECK(cheap.longest <= cheap.time, "%f s at most", cheap.longest);

    // It costs almost three times that: the pace holds, the passes are stretched.
    const OfflinePasses dear(.000005f, .00003f);
    CHECK(dear.updated == dear.all, "%u of %u updated", dear.updated, dear.all);
    CHECK(dear.longest > dear.time && dear.longest <= dear.stretched, "%f s at most", dear.longest);

    // More than a stretched pass has: the frame holds, and every pass does what it has the time for.
    const OfflinePasses late(.00005f, .0003f);
    CHECK(late.updated >= 40 * (late.passes - 1), "%u updated", late.updated);
    CHECK(late.longest <= late.stretched, "%f s at most", late.longest);

    // An update that alone takes more than any pass has is joined by no other of its kind and holds nobody up for good.
    const OfflinePasses heavy(.00001f, .004f);
    CHECK(heavy.together == 1, "%u costly updates in one pass", heavy.together);
    CHECK(heavy.longest <= .004f + heavy.time, "%f s at most", heavy.longest);
    CHECK(heavy.updated >= 5 * (heavy.passes - 1), "%u updated", heavy.updated);
}

namespace
{
// A level of so many objects, one in fifty of which never changes. Every pass the player runs on, some objects move, some
// go and come; an object is seen when it is asked and when its turn comes, a thousand a pass.
struct SwitchedLevel
{
    static constexpr u32 count = 27000, turns = 1000;
    static constexpr float online_distance = 225, offline_distance = 275;

    struct Object
    {
        Fvector position, seen;
        bool online{}, refuses{}, there{true};
        u32 asked{}, back{};

        bool wrong(const Fvector& player, const Fvector& at) const
        {
            const float distance = at.distance_to_sqr(player);
            return online ? distance > _sqr(offline_distance) : distance <= _sqr(online_distance);
        }
    };

    Pcg32 random{27};
    xr_vector<Object> objects = xr_vector<Object>(count);
    CALifeSwitchOrder<Object> order;
    Fvector player{};
    u32 turn = 0;

    SwitchedLevel()
    {
        for (Object& object : objects)
        {
            object.position = object.seen = {random.unit() * 2000, 0, random.unit() * 2000};
            object.refuses = !random.below(50);
            order.add(id(object), &object, object.position, false);
        }
    }

    u16 id(const Object& object) const { return u16(&object - objects.data()); }

    void see(Object& object)
    {
        object.seen = object.position;
        order.see(id(object), object.position, object.online);
    }

    void ask(Object& object)
    {
        if (object.wrong(player, object.position) && !object.refuses)
            object.online = !object.online;
        see(object);
    }

    void leave(Object& object)
    {
        order.remove(id(object));
        object.there = false;
    }

    void pass(u32 number)
    {
        player = {1000 + 700 * cosf(number * .004f), 0, 1000 + 700 * sinf(number * .004f)};
        float last = 0;
        bool leaving = false;
        for (const auto& due : order.find(player, online_distance, offline_distance))
        {
            Object* object = order.object(due.id);
            if (!object)
                continue;
            CHECK(object == &objects[due.id] && object->there && object->wrong(player, object->seen));
            if (due.online != leaving)
            {
                CHECK(due.online, "the ones to come online are first");
                leaving = true;
                last = flt_max;
            }
            CHECK(leaving ? due.distance <= last : due.distance >= last, "object %u is out of order", due.id);
            last = due.distance;

            ++object->asked;
            order.asked(due.id);
            ask(*object);
            // What a script does to other objects meanwhile.
            if (!random.below(20))
                if (Object& other = objects[random.below(count)]; other.there)
                    leave(other);
        }
        for (u32 i = 0; i < turns; ++i, turn = (turn + 1) % count)
            if (objects[turn].there)
                ask(objects[turn]);
        for (u32 i = 0; i < 200; ++i)
        {
            Object& object = objects[random.below(count)];
            object.position.x += random.unit() * 4 - 2;
            object.position.z += random.unit() * 4 - 2;
            if (i < 10 && object.there)
                leave(object);
            else if (i < 20 && !object.there)
            {
                object.there = true;
                object.back = number;
                object.seen = object.position;
                order.add(id(object), &object, object.position, object.online);
            }
        }
    }
};
} // namespace

TEST(alife, the_distance_switches_objects_at_once)
{
    const auto level = std::make_unique<SwitchedLevel>();
    u32 switched = 0;
    for (u32 number = 1; number <= 1500; ++number)
    {
        const bool looked = number % 100 == 1;
        const auto before = looked ? level->objects : xr_vector<SwitchedLevel::Object>();
        level->pass(number);
        if (!looked)
            continue;
        // Every object is on the right side of the distance it was last seen at, as if all of them had been asked.
        u32 late = 0;
        for (u32 i = 0; i < SwitchedLevel::count; ++i)
        {
            const SwitchedLevel::Object& object = level->objects[i];
            if (!object.there || !before[i].there || object.back == number)
                continue;
            late += !object.refuses && object.wrong(level->player, object.seen);
            switched += object.online != before[i].online;
        }
        CHECK(!late, "pass %u: %u objects wait for their turn", number, late);
    }
    CHECK(switched > 300, "%u objects switched in the passes looked at", switched);

    // One that declines is asked once each time the player comes, not every pass.
    u32 asked = 0;
    for (const SwitchedLevel::Object& object : level->objects)
        if (object.refuses)
            asked = std::max(asked, object.asked);
    CHECK(asked > 0 && asked < 20, "asked %u times", asked);
}
