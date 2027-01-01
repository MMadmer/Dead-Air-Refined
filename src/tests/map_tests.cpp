// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The spots of the map (xrGame/alife/map_location_list.h): the list against a plain one, names given once, the layout a save has.

#include "xrCore/xrCore.h"

#include "xrCore/XML/XMLDocument.hpp"
#include "xrGame/alife/map_location_list.h"
#include "xrGame/level/map_manager.h"
#include "xrGame/level/map_spot_style.h"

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

// The kinds the player put away hide their marks and leave each of them as it is.
TEST(map, a_kind_is_put_away_in_one_place)
{
    const CMapLocation stash("treasure_unique", 1), medic("ui_pda2_medic_location", 2), task("secondary_task_location", 3),
        place("primary_object", 4), story("storyline_task_location", 5);
    CMapLocation hidden("treasure", 6);
    hidden.DisableSpot();
    KindsOfMarks kinds;
    CHECK(kinds.Show(stash) && kinds.Show(medic) && kinds.Show(task) && kinds.Show(place) && kinds.Show(story));
    CHECK(!kinds.Show(hidden), "one that is put away by itself");

    kinds.treasures = false;
    CHECK(!kinds.Show(stash) && stash.SpotEnabled() && kinds.Show(medic) && kinds.Show(task) && kinds.Show(place));
    kinds = {.treasures = true, .quest_people = false, .secondary_tasks = false, .primary_objects = false};
    CHECK(kinds.Show(stash) && !kinds.Show(hidden), "a kind that is back does not bring back what was away");
    CHECK(!kinds.Show(medic) && !kinds.Show(task) && !kinds.Show(place));
    CHECK(kinds.Show(story), "a kind nobody puts away");
}

namespace
{
constexpr const char* map_spots = R"(<map_spots>
    <stash hint="disable_hint" store="1" ttl="5">
        <level_map spot="stash_spot" pointer="quest_pointer"/>
        <mini_map spot="stash_mini" spot_a=""/>
    </stash>
    <turned>
        <level_map spot="turned_spot"/>
    </turned>
    <stash_spot width="20" height="10"/>
    <turned_spot width="20" height="10" heading="1"/>
</map_spots>)";
} // namespace

// What map_spots.xml says of a type, and what a location of it takes from that. No window and no screen is asked.
TEST(map, a_type_says_what_its_locations_are)
{
    XMLDocument file;
    CHECK(file.Set(map_spots));
    MapSpotStyles styles;
    styles.Read(file, 0.5f);

    const u16 stash = styles.Find("stash"), turned = styles.Find("turned"), nothing = styles.Find("nobody_wrote_it_down");
    CHECK(stash != turned && turned != nothing && styles.Find("stash") == stash);
    const auto node = [&styles](const u16 number) { return std::string(styles.Node(number).path.c_str()); };
    {
        const MapSpotStyle& style = styles[stash];
        CHECK(style.ttl == 5000 && style.flags.test(CMapLocation::eTTL) && style.flags.test(CMapLocation::eSerializable));
        CHECK(!style.flags.test(CMapLocation::eHideInOffline) && !style.flags.test(CMapLocation::ePosToActor));
        CHECK(style.size.x == 10.f && style.size.y == 10.f, "a width follows the screen");
        CHECK(node(style.level.spot) == "stash_spot" && node(style.level.pointer) == "quest_pointer");
        CHECK(node(style.level.border) == "level_map_spot_border" && style.level.border_inactive == MapSpotLook::Nothing);
        CHECK(node(style.mini.spot) == "stash_mini" && style.mini.border == MapSpotLook::Nothing);
        CHECK(styles.Node(style.mini.spot).kind == MapSpotKind::MiniMap && style.complex.spot == MapSpotLook::Nothing);
        CHECK(!style.IsBlank() && styles[nothing].IsBlank());
    }
    CHECK(styles[turned].size.x == 20.f, "one that turns does not");

    CMapLocation location("stash", 7);
    location.Wear(styles);
    CHECK(location.Style() == stash && location.Serializable() && !location.HintEnabled() && location.SpotEnabled());

    // Another file: the types keep their numbers and say what it says.
    XMLDocument other;
    CHECK(other.Set("<map_spots><stash hint='another'/></map_spots>"));
    const u32 revision = styles.Revision();
    styles.Read(other, 1.f);
    CHECK(styles.Revision() != revision && styles.Find("stash") == stash);
    CHECK(styles[stash].hint == "another" && styles[stash].IsBlank() && !styles[stash].ttl);
    location.Wear(styles);
    CHECK(!location.SpotEnabled(), "there is nothing to show");
}
