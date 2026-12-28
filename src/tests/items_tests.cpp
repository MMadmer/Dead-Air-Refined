// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The definitions of items (xrGame/base/item_def.h) and the lists that hold them (item_list.h): each is what its section says, and
// every list answers as a walk over it would.

#include "xrCore/xrCore.h"

#include "xrGame/base/item_def.h"
#include "xrGame/item/item_list.h"

#include "check.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
struct Settings
{
    explicit Settings(std::string text_) : text(std::move(text_)), reader(text.data(), text.size()), ini(&reader) {}

    std::string text;
    IReader reader;
    CInifile ini;
};

constexpr const char* bottles = R"([no_immunity]
burn_immunity = 0.5
strike_immunity = 1
shock_immunity = 1
wound_immunity = 1
radiation_immunity = 1
telepatic_immunity = 1
chemical_burn_immunity = 1
explosion_immunity = 1
fire_wound_immunity = 0.25

[vodka]
immunities_sect = no_immunity
inv_name = st_vodka
inv_name_short = st_vodka_short
description = st_vodka_descr
inv_weight = 0.7
cost = 120
slot = 12
quest_item = true
condition_drain = 0.01
sprint_allowed = false
icons_texture = ui\ui_bottles
inv_grid_x = 3
inv_grid_y = 4
inv_grid_width = 1
inv_grid_height = 2
inv_grid_addon_x = 9
kill_msg_width = 32
upgr_icon_x = 7

[vodka_2]:vodka
cost = 80

[vodka_3]:vodka
cost = 40

[rope_2]:vodka
sprint_allowed = false
slot = -1

[decoration]
inv_grid_x = 1
)";
} // namespace

TEST(items, a_section_is_read_as_it_is_written)
{
    const Settings settings(bottles);
    const ItemDef def(settings.ini, "vodka");
    def.require_item(settings.ini);
    def.require_icon(settings.ini);

    CHECK(def.name() == "st_vodka" && def.name_short() == "st_vodka_short" && def.description() == "st_vodka_descr");
    CHECK(def.weight == 0.7f && def.cost == 120 && def.base_slot == 13);
    CHECK(def.quest_item && !def.belt && def.can_take && def.can_trade && !def.sprint_allowed && def.default_to_ruck);
    CHECK(def.condition_drain == 0.01f);
    CHECK(def.immunities.GetHitImmunity(ALife::eHitTypeBurn) == 0.5f);
    CHECK(def.immunities.GetHitImmunity(ALife::eHitTypeFireWound) == 0.25f);
    CHECK(def.immunities.GetHitImmunity(ALife::eHitTypePhysicStrike) == 1.f);

    const Frect rect = def.icon.texture_rect();
    CHECK(def.icon.texture == "ui\\ui_bottles");
    CHECK(rect.lt.x == 150.f && rect.lt.y == 200.f && rect.rb.x == 200.f && rect.rb.y == 300.f);
    CHECK(def.addon_icon.x == 9.f && def.addon_icon.y == 4.f && def.addon_icon.height == 2.f);
    CHECK(def.kill_message.rb.x == 32.f && def.upgrade_icon.lt.x == 7);

    const ItemDef shouted(settings.ini, "VODKA");
    CHECK(shouted.cost == 120 && shouted.quest_item, "a section is one whatever the case of its name");
}

TEST(items, a_section_that_is_no_item_has_its_icon_and_defaults)
{
    const Settings settings(bottles);
    const ItemDef rope(settings.ini, "rope_2");
    CHECK(rope.base_slot == NO_ACTIVE_SLOT);
    CHECK(rope.sprint_allowed, "what the hands do is read of an item they can hold");

    const ItemDef decoration(settings.ini, "decoration");
    CHECK(!decoration.has_icon() && decoration.icon.x == 1.f);
    CHECK(decoration.name().size() == 0 && decoration.weight == 0.f);

    const ItemDef nothing(settings.ini, shared_str());
    CHECK(!nothing.has_icon() && !nothing.icon.texture.size());
}

TEST(items, the_uses_left_are_one_kind)
{
    const Settings settings(bottles);
    const ItemDef full(settings.ini, "vodka"), third(settings.ini, "vodka_3"), rope(settings.ini, "rope_2");
    CHECK(full.quick_kind == "vodka" && full.quick_uses == 1);
    CHECK(third.quick_kind == full.quick_kind && third.quick_uses == 3);
    CHECK(rope.quick_kind == "rope_2" && rope.quick_uses == 1, "there is no rope to be used twice");
}

TEST(items, settings_read_again_change_a_definition_where_it_stands)
{
    const Settings before(bottles);
    std::string text = bottles;
    text.replace(text.find("cost = 120"), 10, "cost = 121");
    const Settings after(text);

    const CInifile* const own = pSettings;
    pSettings = &before.ini;
    ItemDefTable table;
    const ItemDef& def = table["vodka"];
    for (int i = 0; i < 2000; ++i)
        table[shared_str(("section_" + std::to_string(i)).c_str())];
    CHECK(def.cost == 120 && &def == &table["vodka"]);
    pSettings = &after.ini;
    table.reread();
    CHECK(def.cost == 121 && &def == &table["vodka"]);
    pSettings = own;
}

// The catalog of item keys is made from the code: what it says a missing key means is what the definition holds.
TEST(items, the_catalog_says_the_same_defaults)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/configs/item_catalog.ltx", std::ios::binary);
    const Settings catalog(std::string(std::istreambuf_iterator<char>(file), {}));

    const ItemDef def;
    const auto text = [](bool value) { return std::string(value ? "true" : "false"); };
    const std::pair<const char*, std::string> defaults[] = {
        {"belt", text(def.belt)},
        {"can_take", text(def.can_take)},
        {"can_trade", text(def.can_trade)},
        {"quest_item", text(def.quest_item)},
        {"system_item", text(def.system_item)},
        {"dont_stack", text(def.no_stack)},
        {"max_stack", "0"},
        {"ignore_slots_blocked", text(def.ignores_slots_blocked)},
        {"highlight_equipped", text(def.highlight_equipped)},
        {"default_to_ruck", text(def.default_to_ruck)},
        {"sprint_allowed", text(def.sprint_allowed)},
        {"control_inertion_factor", "1"},
        {"condition_drain", "0"},
        {"kill_msg_x", "0"},
        {"upgr_icon_width", "0"},
    };
    CHECK(def.control_inertion == 1.f && def.condition_drain == 0.f && def.kill_message.lt.x == 0.f && !def.upgrade_icon.rb.x);
    for (const auto& [key, value] : defaults)
    {
        const std::string section = std::string("item.") + key;
        const char* said = catalog.ini.read_if_exists<pcstr>(section.c_str(), "default", "<none>");
        CHECK(value == said, "%s: the catalog says %s, the definition %s", key, said, value.c_str());
    }
    for (const char* key : {"inv_name", "inv_name_short", "inv_weight", "cost", "inv_grid_x", "inv_grid_height"})
    {
        const std::string section = std::string("item.") + key;
        CHECK(catalog.ini.line_exist(section.c_str(), "required"), "%s", key);
    }
}

namespace
{
struct Thing
{
    shared_str m_section_id;
    bool useful{true};
    u32 number{}, place_number{};
};

using AllThings = ItemList<Thing, &Thing::number>;
using PlaceThings = ItemList<Thing, &Thing::place_number>;

xr_vector<shared_str> thing_sections(u32 count)
{
    xr_vector<shared_str> sections;
    for (u32 i = 0; i < count; ++i)
        sections.emplace_back(("thing_" + std::to_string(i)).c_str());
    return sections;
}

template <typename List>
void check_against_a_walk(const List& list, const xr_vector<Thing*>& walk, const xr_vector<shared_str>& sections,
    const xr_vector<Thing>& things)
{
    CHECK(list.items() == walk, "the order");
    for (const Thing& thing : things)
        CHECK(list.contains(&thing) == (std::ranges::find(walk, &thing) != walk.end()));

    for (const shared_str& section : sections)
    {
        CHECK(list.count(section) == u32(std::ranges::count_if(walk, [&](const Thing* thing) { return thing->m_section_id == section; })));

        const auto found = std::ranges::find_if(
            walk, [&](const Thing* thing) { return thing->m_section_id == section && thing->useful; });
        CHECK(list.find(section, [](const Thing* thing) { return thing->useful; }) == (found == walk.end() ? nullptr : *found));

        xr_vector<Thing*> visited, wanted;
        list.for_each(section, [&](Thing* thing) { visited.push_back(thing); });
        std::ranges::copy_if(walk, std::back_inserter(wanted), [&](const Thing* thing) { return thing->m_section_id == section; });
        CHECK(visited == wanted);
    }
}
} // namespace

// Things come, go from the ruck to the belt and back, and leave, as in an inventory: the lists answer what a walk over
// plain rows does.
TEST(items, a_list_answers_as_a_walk_over_it)
{
    tests::Random random;
    const xr_vector<shared_str> sections = thing_sections(24);
    xr_vector<Thing> things(500);
    for (Thing& thing : things)
        thing.m_section_id = sections[random.below(u32(sections.size() - 1))];

    AllThings all;
    PlaceThings ruck, belt;
    xr_vector<Thing*> all_walk, ruck_walk, belt_walk;

    for (u32 step = 0; step < 20000; ++step)
    {
        Thing& thing = things[random.below(u32(things.size()))];
        thing.useful = random.below(4) != 0;
        if (!all.contains(&thing))
        {
            all.push_back(&thing);
            ruck.push_back(&thing);
            all_walk.push_back(&thing);
            ruck_walk.push_back(&thing);
        }
        else if (random.below(2))
        {
            const bool to_belt = ruck.contains(&thing);
            CHECK((to_belt ? ruck : belt).erase(&thing));
            (to_belt ? belt : ruck).push_back(&thing);
            std::erase(to_belt ? ruck_walk : belt_walk, &thing);
            (to_belt ? belt_walk : ruck_walk).push_back(&thing);
        }
        else
        {
            CHECK(all.erase(&thing));
            CHECK(ruck.erase(&thing) != belt.erase(&thing), "in one of the two places");
            std::erase(all_walk, &thing);
            std::erase(ruck_walk, &thing);
            std::erase(belt_walk, &thing);
        }

        if (step % 500 == 0)
        {
            check_against_a_walk(all, all_walk, sections, things);
            check_against_a_walk(ruck, ruck_walk, sections, things);
            check_against_a_walk(belt, belt_walk, sections, things);
        }
    }

    ruck.clear();
    check_against_a_walk(ruck, {}, sections, things);
}

TEST(items_bench, a_script_walks_an_inventory_by_number)
{
    const xr_vector<shared_str> sections = thing_sections(100);
    for (const u32 size : {50u, 200u, 800u})
    {
        xr_vector<Thing> things(size);
        AllThings all;
        for (u32 i = 0; i < size; ++i)
        {
            things[i].m_section_id = sections[i % sections.size()];
            all.push_back(&things[i]);
        }

        constexpr u32 rounds = 1000;
        u64 seen = 0;
        const tests::Stopwatch by_number;
        for (u32 round = 0; round < rounds; ++round)
        {
            for (u32 i = 0; i < all.size(); ++i)
                seen += all[i]->number;
        }
        const double numbers = by_number.ms();

        const tests::Stopwatch by_section;
        for (u32 round = 0; round < rounds; ++round)
        {
            for (const shared_str& section : sections)
                seen += all.count(section);
        }
        std::printf("%4u items: a walk by number %.3f us, the counts of 100 sections %.3f us (%llu)\n", size,
            numbers * 1000.0 / rounds, by_section.ms() * 1000.0 / rounds, static_cast<unsigned long long>(seen));
    }
}
