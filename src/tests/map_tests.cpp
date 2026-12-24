// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The spots of the map (xrGame/map_location_list.h): the list against a plain one, names given once, the layout a save has.

#include "xrCore/xrCore.h"

#include "xrGame/map_location_list.h"

#include "check.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

namespace
{
constexpr const char* types[] = {"friend_location", "enemy_location", "secondary_task_location", "deadbody_location"};

struct Expected
{
    MapLocationId id;
    shared_str type;
    u16 object;
};

template <typename Registry>
std::string Saved(Registry& registry)
{
    CMemoryWriter writer;
    registry.Registry::save(writer);
    return {reinterpret_cast<const char*>(writer.pointer()), writer.size()};
}

void AppendRaw(std::string& text, const void* data, const size_t size)
{
    text.append(static_cast<const char*>(data), size);
}

void AppendLocation(
    std::string& text, const u16 object, const char* type, const char* hint, const u32 flags, const char* task)
{
    AppendRaw(text, &object, sizeof(object));
    text.append(type).push_back('\0');
    text.push_back('\0');
    text.append(hint).push_back('\0');
    AppendRaw(text, &flags, sizeof(flags));
    text.append(task).push_back('\0');
}
} // namespace

// The list against one that is searched from its beginning: the same locations in the same order, the same first one of
// a type over an object, and no name of a location that is gone finds anything.
TEST(map, the_list_keeps_what_a_plain_one_keeps)
{
    tests::Random random;
    MapLocationList list;
    std::vector<Expected> expected;
    std::vector<MapLocationId> gone;

    const auto is_the_same = [&] {
        CHECK(list.Size() == expected.size());
        const auto same = [](const CMapLocation& location, const Expected& e) {
            return location.Id() == e.id && location.Type() == e.type && location.ObjectID() == e.object;
        };
        CHECK(std::equal(list.begin(), list.end(), expected.begin(), expected.end(), same));
        CHECK(std::ranges::is_sorted(list, {}, &CMapLocation::Number));
        CHECK(std::ranges::none_of(gone, [&](const MapLocationId id) { return list.Find(id); }));
        for (const Expected& e : expected)
        {
            const CMapLocation* location = list.Find(e.id);
            CHECK(location && location->ObjectID() == e.object && location->Type() == e.type);
        }
    };

    for (u32 step = 0; step < 10'000; ++step)
    {
        const shared_str type = types[random.below(u32(std::size(types)))];
        const u16 object = u16(random.below(300));
        const u32 action = random.below(16);
        if (action < 9)
        {
            const MapLocationId id = list.Add({type, object});
            CHECK(id);
            expected.push_back({id, type, object});
        }
        else if (action < 14 && !expected.empty())
        {
            const auto one = expected.begin() + random.below(u32(expected.size()));
            CHECK(list.Remove(one->id));
            CHECK(!list.Remove(one->id));
            gone.push_back(one->id);
            expected.erase(one);
        }
        else if (action == 14 && step % 20 == 0)
        {
            const auto of_object = [&](const auto& e) { return e.object % 7 == object % 7; };
            for (const Expected& e : expected)
                if (of_object(e))
                    gone.push_back(e.id);
            const size_t removed =
                list.RemoveIf([&](const CMapLocation& location) { return location.ObjectID() % 7 == object % 7; });
            CHECK(removed == std::erase_if(expected, of_object));
        }

        const auto first =
            std::ranges::find_if(expected, [&](const Expected& e) { return e.type == type && e.object == object; });
        const CMapLocation* found = list.Find(type, object);
        CHECK(first == expected.end() ? !found : found && found->Id() == first->id);

        if (step % 500 == 0)
            is_the_same();
    }
    is_the_same();

    MapLocationList copy = list;
    list.RemoveIf([](const CMapLocation&) { return true; });
    CHECK(list.IsEmpty());
    CHECK(copy.Size() == expected.size() && (expected.empty() || copy.Find(expected.front().id)));
}

// However often a place is given to another location, an old name never finds the new one.
TEST(map, a_name_is_never_given_twice)
{
    MapLocationList list;
    const MapLocationId stays = list.Add({"stays", 1});
    std::vector<MapLocationId> names;
    for (u32 i = 0; i < 3 * MapLocationId::MaxGeneration; ++i)
    {
        names.push_back(list.Add({"comes_and_goes", 2}));
        CHECK(list.Remove(names.back()));
    }
    const auto less = [](const MapLocationId a, const MapLocationId b) {
        return std::pair(a.slot(), a.generation()) < std::pair(b.slot(), b.generation());
    };
    std::ranges::sort(names, less);
    CHECK(std::ranges::adjacent_find(names) == names.end());
    CHECK(list.Find(stays) && list.Size() == 1);
    CHECK(!list.Find(MapLocationId{}));
}

// Byte for byte what the saves of the game hold.
TEST(map, a_save_keeps_its_layout)
{
    CMapLocationRegistry registry;
    MapLocationList locations;

    CMapLocation task("secondary_task_location", 517);
    task.SetHint("st_task_hint");
    task.SetOwnerTask("find_the_case");
    task.SetSerializable(true);
    task.EnablePointer();
    CMapLocation mark("ui_pda2_scout_location", 12);
    mark.SetHint("disable_hint");
    mark.SetSerializable(true);
    mark.SetUserDefinedFlag(true);
    mark.DisableSpot();

    locations.Add(task);
    locations.Add({"enemy_location", 40}); // does not say that it is to be saved
    locations.Add(mark);
    registry.add(1, locations);

    std::string expected;
    const u32 owners = 1, count = 2;
    const u16 owner = 1;
    AppendRaw(expected, &owners, sizeof(owners));
    AppendRaw(expected, &owner, sizeof(owner));
    AppendRaw(expected, &count, sizeof(count));
    AppendLocation(expected, 517, "secondary_task_location", "st_task_hint", 0x1 | 0x10 | 0x20 | 0x80, "find_the_case");
    AppendLocation(expected, 12, "ui_pda2_scout_location", "", 0x1 | 0x100, "");
    std::string saved = Saved(registry);
    CHECK(saved == expected);

    CMapLocationRegistry loaded;
    IReader reader(saved.data(), saved.size());
    loaded.load(reader);
    CHECK(reader.eof());
    CHECK(Saved(loaded) == expected);

    MapLocationList* list = loaded.object(1, true);
    CHECK(list && list->Size() == 2);
    const CMapLocation* scout = list->Find("ui_pda2_scout_location", 12);
    CHECK(scout && !scout->SpotEnabled() && !scout->HintEnabled() && scout->IsUserDefined());
    CHECK(list->Find("secondary_task_location", 517)->OwnerTask() == "find_the_case");
}
