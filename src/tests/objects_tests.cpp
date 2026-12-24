// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Names of an object that outlive it (xrEngine/ObjectRef.h): handles, references, marks and watches, while objects come and go
// and other threads read.

#include "xrCore/xrCore.h"

#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IdMarks.h"
#include "xrEngine/ObjectRef.h"

#include "check.h"

#include <atomic>
#include <memory>
#include <thread>
#include <utility>

namespace
{
// The table never looks into an object: any address does for one.
IGameObject* object(const size_t number) { return reinterpret_cast<IGameObject*>((number + 1) * 16); }

xr_vector<int> told;

struct Listener
{
    int number{};
    ObjectWatch watch;
    ObjectWatch* clears{};
    ObjectTable* watches_again{};

    void gone(IGameObject* object)
    {
        told.push_back(number);
        if (clears)
            clears->clear();
        if (watches_again)
            listen(*watches_again, 7);
    }

    void listen(ObjectTable& table, const u16 id) { table.watch(id, watch, MakeDelegate<&Listener::gone>(this)); }
};

// Says goodbye to what leaves its touch, by its own update or by the end of the object, as Feel::Touch does.
struct Toucher
{
    Feel::Touched touched;
    xr_vector<const IGameObject*> farewells;

    void gone(IGameObject* object)
    {
        if (touched.remove(object))
            farewells.push_back(object);
    }

    void touch(const u16 id)
    {
        touched.add(object(id), g_objects.handle(id, object(id)), MakeDelegate<&Toucher::gone>(this));
    }

    void update(const IGameObject* marked_for_destruction)
    {
        touched.sweep([marked_for_destruction](const IGameObject* one) { return one != marked_for_destruction; },
            [this](const IGameObject* one) { farewells.push_back(one); });
    }
};
} // namespace

TEST(objects, a_handle_is_empty_once_its_object_is_gone)
{
    struct Held
    {
        IGameObject* object{};
        ObjectHandle handle;
    };
    constexpr u16 ids = 500;
    const auto table = std::make_unique<ObjectTable>();
    xr_vector<Held> current(ids);
    xr_vector<Held> past(4000);

    tests::Random random;
    bool gone = true;
    for (size_t step = 0; step < 100000; ++step)
    {
        const u16 id = u16(random.below(ids));
        Held& held = current[id];
        past[step % past.size()] = held;
        // An object leaves its id, or another one takes it over; the id is free for a while or is not.
        const bool leaves = random.below(3) == 0;
        if (leaves && held.object)
            table->leave(id);
        held = {};
        if (!leaves)
        {
            held.object = object(step);
            table->enter(id, held.object);
            held.handle = table->handle(id, held.object);
        }

        const Held& other = current[random.below(ids)];
        CHECK(table->find(other.handle) == other.object);
        CHECK(table->find(id) == held.object);
        if (step % 100 == 0)
            for (const Held& old : past)
                gone &= !table->holds(old.handle) || old.object == current[old.handle.id].object;
    }
    CHECK(gone);
    CHECK(!table->find(ObjectHandle{}) && !table->find(ObjectTable::no_id));
}

TEST(objects, a_handle_is_given_to_the_object_that_has_the_id)
{
    const auto table = std::make_unique<ObjectTable>();
    table->enter(3, object(1));
    CHECK(table->handle(3, object(1)));
    CHECK(!table->handle(3, object(2)) && !table->handle(4, object(1)));
    CHECK(!table->handle(3, nullptr) && !table->handle(ObjectTable::no_id, object(1)));

    // entering again changes nothing for whoever remembers the object
    const ObjectHandle handle = table->handle(3, object(1));
    table->enter(3, object(1));
    CHECK(table->find(handle) == object(1));
}

TEST(objects, a_reference_to_a_part_is_as_good_as_its_object)
{
    constexpr u16 id = 65000;
    int part = 5;
    g_objects.enter(id, object(1));
    const ObjectRef<int> ref{&part, g_objects.handle(id, object(1))};
    CHECK(ref && ref == &part && *ref == 5);

    g_objects.leave(id);
    CHECK(!ref && ref == nullptr);
    g_objects.enter(id, object(1));
    CHECK(!ref);
    g_objects.leave(id);
    CHECK(!ObjectRef<int>{});
}

TEST(objects, watches_are_told_once_and_the_latest_first)
{
    const auto table = std::make_unique<ObjectTable>();
    xr_vector<Listener> listeners(5);
    for (int i = 0; i < 5; ++i)
    {
        listeners[i].number = i;
        listeners[i].listen(*table, i == 4 ? 8 : 7);
    }
    listeners[1].watch.clear();

    told.clear();
    table->enter(7, object(7));
    table->tell(7, object(7));
    CHECK(told == xr_vector<int>({3, 2, 0}));
    CHECK(!listeners[0].watch && listeners[4].watch);
    table->tell(7, object(7));
    CHECK(told.size() == 3);

    // the end nobody was told of leaves no watch behind
    table->enter(8, object(8));
    table->leave(8);
    CHECK(!listeners[4].watch && told.size() == 3);
}

TEST(objects, a_reaction_may_change_the_watches)
{
    const auto table = std::make_unique<ObjectTable>();
    table->enter(7, object(7));
    xr_vector<Listener> listeners(4);
    for (int i = 0; i < 4; ++i)
    {
        listeners[i].number = i;
        listeners[i].listen(*table, 7);
    }
    listeners[3].clears = &listeners[2].watch;
    listeners[1].watches_again = table.get();

    told.clear();
    table->tell(7, object(7));
    CHECK(told == xr_vector<int>({3, 1, 0}));
    CHECK(listeners[1].watch);
    table->leave(7);
    CHECK(!listeners[1].watch);
}

TEST(objects, a_watch_moves_with_its_owner)
{
    const auto table = std::make_unique<ObjectTable>();
    table->enter(7, object(7));
    Listener listeners[6];
    xr_vector<ObjectWatch> watches;
    for (int i = 0; i < 6; ++i)
    {
        listeners[i].number = i;
        listeners[i].listen(*table, 7);
        watches.push_back(std::move(listeners[i].watch));
    }
    CHECK(!listeners[0].watch);
    watches.erase(watches.begin() + 2);
    watches[0] = std::move(watches[4]);
    watches.pop_back();

    told.clear();
    table->tell(7, object(7));
    CHECK(told == xr_vector<int>({5, 4, 3, 1}));
}

TEST(objects, what_was_touched_leaves_once_whoever_is_first)
{
    constexpr u16 ids[]{61'001, 61'002, 61'003};
    Toucher toucher;
    for (const u16 id : ids)
    {
        g_objects.enter(id, object(id));
        toucher.touch(id);
    }

    // The update of the owner comes between the mark and the end of the object.
    toucher.update(object(ids[1]));
    CHECK(toucher.farewells == xr_vector<const IGameObject*>({object(ids[1])}));
    g_objects.tell(ids[1], object(ids[1]));
    CHECK(toucher.farewells.size() == 1 && toucher.touched.size() == 2);

    // The object ends before the owner's update.
    g_objects.tell(ids[0], object(ids[0]));
    CHECK(toucher.farewells.size() == 2 && toucher.farewells.back() == object(ids[0]));
    toucher.update(object(ids[0]));
    CHECK(toucher.farewells.size() == 2 && toucher.touched.size() == 1 && toucher.touched[0] == object(ids[2]));

    // The owner that lets go of everything says nothing, and hears nothing after.
    toucher.touched.clear();
    g_objects.tell(ids[2], object(ids[2]));
    CHECK(toucher.farewells.size() == 2 && toucher.touched.empty());

    for (const u16 id : ids)
        g_objects.leave(id);
}

TEST(objects, a_reader_of_any_thread_finds_the_object_or_nothing)
{
    const auto table = std::make_unique<ObjectTable>();
    std::atomic<u64> shown{}; // the number of an object and the generation it has in its id
    std::atomic<bool> stop{};
    std::atomic<u32> wrong{};

    xr_vector<std::thread> readers;
    for (int i = 0; i < 3; ++i)
        readers.emplace_back([&]
        {
            while (!stop)
            {
                const u64 seen = shown;
                const IGameObject* found = table->find(ObjectHandle{9, u16(seen)});
                if (found && found != object(size_t(seen >> 16)))
                    ++wrong;
            }
        });

    for (size_t step = 0; step < 60000; ++step)
    {
        table->enter(9, object(step));
        shown = u64(step) << 16 | table->handle(9, object(step)).generation;
        if (step % 2)
            table->leave(9);
    }
    stop = true;
    for (std::thread& reader : readers)
        reader.join();
    CHECK(!wrong);
}

TEST(objects, marks_are_read_and_stay)
{
    IdMarks<0xffff> marks;
    for (const size_t id : {size_t(65534), size_t(0), size_t(64)})
        marks.mark(id);
    xr_vector<size_t> seen;
    marks.each([&](const size_t id)
    {
        seen.push_back(id);
        marks.unmark(64);
    });
    CHECK(seen == xr_vector<size_t>({0, 64, 65534}) || seen == xr_vector<size_t>({0, 65534}));
    seen.clear();
    marks.each([&](const size_t id) { seen.push_back(id); });
    CHECK(seen == xr_vector<size_t>({0, 65534}));
}
