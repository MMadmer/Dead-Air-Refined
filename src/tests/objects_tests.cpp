// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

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
