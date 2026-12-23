// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "xrGame/item_def.h"

#include "check.h"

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
    CHECK(rect.x1 == 150.f && rect.y1 == 200.f && rect.x2 == 200.f && rect.y2 == 300.f);
    CHECK(def.addon_icon.x == 9.f && def.addon_icon.y == 4.f && def.addon_icon.height == 2.f);
    CHECK(def.kill_message.x2 == 32.f && def.upgrade_icon.x1 == 7);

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
        {"ignore_slots_blocked", text(def.ignores_slots_blocked)},
        {"highlight_equipped", text(def.highlight_equipped)},
        {"default_to_ruck", text(def.default_to_ruck)},
        {"sprint_allowed", text(def.sprint_allowed)},
        {"control_inertion_factor", "1"},
        {"condition_drain", "0"},
        {"kill_msg_x", "0"},
        {"upgr_icon_width", "0"},
    };
    CHECK(def.control_inertion == 1.f && def.condition_drain == 0.f && def.kill_message.x1 == 0.f && !def.upgrade_icon.x2);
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
