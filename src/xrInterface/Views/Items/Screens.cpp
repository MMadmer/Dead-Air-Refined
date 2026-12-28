// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIItemCompare.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// A grid with everything a cell can show.
CUIWindow* make_cells()
{
    auto* const list = xr_new<CUIDragDropListEx>();
    list->InitDragDropList({340.f, 134.f}, {351.f, 500.f});
    list->SetCellSize({31, 41});
    list->SetStartCellsCapacity({11, 12});
    list->SetAutoGrow(true);
    list->SetGrouping(true);
    list->SetConditionProgBarVisibility(true);

    auto looks = std::make_unique<SUIGridLooks>(SUIGridLooks::Overlays());
    constexpr std::pair<SUIGridLooks::Look, pcstr> styles[] = {
        {SUIGridLooks::Empty, "cell_grid"},
        {SUIGridLooks::Item, "cell_item"},
        {SUIGridLooks::Selected, "cell_selected"},
        {SUIGridLooks::Marked, "cell_marked"},
        {SUIGridLooks::Related, "cell_related"},
        {SUIGridLooks::Blocked, "cell_blocked"},
        {SUIGridLooks::Drop, "cell_drop"},
    };
    for (const auto& [look, name] : styles)
        if (const SUIShapeSkin* skin = UITheme::Skin(name))
            looks->looks[look] = skin->looks[SUIShapeSkin::Normal];
    list->SetGridLooks(std::move(looks));

    xr_vector<ui::ItemView> things;
    const auto add = [&things](Ivector2 size, u32 stack) -> ui::ItemView&
    {
        ui::ItemView& thing = things.emplace_back();
        thing.id = u16(things.size());
        thing.size = thing.icon.size = size;
        thing.stack = stack;
        return thing;
    };
    for (const float condition : {1.f, 0.5f, 0.1f})
        add({5, 2}, 0).condition = condition;
    add({2, 1}, 0).upgraded = true;
    for (int i = 0; i < 12; ++i)
        add({1, 1}, 1);
    for (int i = 0; i < 5; ++i)
    {
        ui::ItemView& box = add({1, 1}, 2);
        box.rounds = true;
        box.uses = box.uses_most = 30;
    }
    ui::ItemView& food = add({1, 1}, 0);
    food.condition = 0.6f;
    food.uses = 3;
    food.uses_most = 5;
    for (u8 mode = 1; mode <= 3; ++mode)
        add({1, 1}, 0).select_mode = mode;
    list->Show(things);

    list->SetCellState([](CUICellItem* cell) -> u8
    {
        if (cell->view().upgraded)
            return CUIDragDropListEx::cellPicked;
        if (cell->view().select_mode == 3)
            return CUIDragDropListEx::cellDimmed;
        return 0;
    });
    return list;
}

ui::ItemCard sample_card(const pcstr name, const ui::ItemCard::Kind kind)
{
    ui::ItemCard card;
    card.item.name = card.item.name_short = name;
    card.kind = kind;
    card.weight = 3.85f;
    card.scales.push_back({"condition", "ui_inv_condition", 0.64f, 0.81f, ui::Tone::Warn});
    card.story = card.text = "One line of the description after another, until they take more than the width of the card holds.";
    return card;
}

CUIWindow* card_window(const ui::ItemCard& card, const pcstr trade_tip = nullptr)
{
    auto* window = xr_new<CUIItemInfo>();
    if (window->InitItemInfo("actor_menu_item.xml"))
        window->Show(card, 12300, trade_tip);
    else
        xr_delete(window);
    return window;
}

CUIWindow* make_weapon_card()
{
    ui::ItemCard card = sample_card("weapon", ui::ItemCard::Kind::Weapon);
    for (const pcstr row : {"reliability", "accuracy", "handling", "damage", "rpm"})
        card.scales.push_back({row, row, 0.58f, 0.72f});
    ui::ItemRounds& rounds = card.rounds.emplace();
    for (int i = 0; i < 6; ++i)
        rounds.kinds.emplace_back().loaded = i == 0;
    rounds.left = 24;
    rounds.most = 30;
    card.faults = "one fault of the weapon, another fault of the weapon, one more fault of the weapon";
    card.upgrades.push_back({.property = "prop_recoil", .words = "recoil -5 %", .value = "-5 %", .percent = 5, .way = -1, .good = 1});
    for (const pcstr sign : {"rifle", "warning", ""})
        card.notes.push_back({sign, "what this list of the description holds"});
    return card_window(card, "st_no_trade_tip_1");
}

CUIWindow* make_armour_card()
{
    ui::ItemCard card = sample_card("a suit whose name is longer than the line", ui::ItemCard::Kind::Armour);
    for (const pcstr row : {"burn_immunity", "shock_immunity", "chemical_burn_immunity", "radiation_immunity", "telepatic_immunity",
             "strike_immunity", "wound_immunity", "explosion_immunity", "fire_wound_immunity"})
        card.scales.push_back({row, row, 0.4f});
    return card_window(card);
}

CUIWindow* make_artefact_card()
{
    ui::ItemCard card = sample_card("artefact", ui::ItemCard::Kind::Worth);
    card.scales.clear();
    for (const pcstr row : {"condition", "health_restore_speed", "radiation_restore_speed", "burn_immunity", "additional_weight"})
        card.facts.push_back({row, row, 0.001f, ui::Tone::Good});
    card.facts.back().tone = ui::Tone::Bad;
    return card_window(card);
}

CUIWindow* make_food_card()
{
    ui::ItemCard card = sample_card("food", ui::ItemCard::Kind::Plain);
    for (const pcstr row : {"boost_satiety", "boost_radiation", "boost_anabiotic", "boost_time"})
        card.facts.push_back({row, row, 0.2f, ui::Tone::Good});
    return card_window(card);
}

// More things and more rows than the window holds without its bar.
CUIWindow* make_comparison()
{
    ui::Comparison& model = ui::comparison();
    constexpr u16 count = 8;
    xr_vector<ui::ComparedItem> items(count);
    for (u16 i = 0; i < count; ++i)
    {
        items[i].item.id = i;
        items[i].item.name = i % 2 ? "thing" : "a thing with a longer name";
        items[i].item.size = {i % 2 ? 2 : 5, 2};
        items[i].score = float(i + 1) / float(count);
        items[i].best = i + 1 == count;
    }
    model.items.Set(std::move(items));
    xr_vector<ui::ComparedRow> rows;
    for (int i = 0; i < 14; ++i)
    {
        string32 id;
        xr_sprintf(id, "property %d", i);
        ui::ComparedRow& row = rows.emplace_back(ui::ComparedRow{id, id});
        for (u16 cell = 0; cell < count; ++cell)
            row.cells.push_back(cell == 2 ? ui::ComparedRow::Cell{} : ui::ComparedRow::Cell{float(cell + 1) / float(count), "0.25", cell + 1 == count});
    }
    model.rows_most = u32(rows.size());
    model.rows.Set(std::move(rows));

    CUIXml menu;
    menu.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu.xml", false);
    auto* window = xr_new<CUIItemCompare>();
    if (!window->Init(menu))
        xr_delete(window);
    return window;
}

constexpr SScreen item_screens[] = {
    {"cells", "actor_menu_cell.xml", make_cells},
    {"card_of_weapon", "actor_menu_item.xml", make_weapon_card},
    {"card_of_armour", "actor_menu_item.xml", make_armour_card},
    {"card_of_artefact", "af_params.xml", make_artefact_card},
    {"card_of_food", "booster_params.xml", make_food_card},
    {"comparison", "actor_menu_compare.xml", make_comparison},
};
} // namespace

extern const std::span<const SScreen> g_screens_items;
const std::span<const SScreen> g_screens_items{item_screens};
