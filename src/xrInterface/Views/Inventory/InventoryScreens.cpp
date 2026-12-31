// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/InventoryScreens.h"

#include "xrInterface/Model/Container.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Inventory/UIContainerWnd.h"

namespace
{
constexpr u16 PLAYER = 1, OTHER = 2;

ui::ItemView made_up_item(u16 id, pcstr section, Ivector2 size, u8 category, float condition = -1.f)
{
    ui::ItemView item;
    item.id = id;
    item.section = section;
    item.name = item.name_short = section;
    item.size = size;
    item.category = category;
    item.condition = condition;
    item.price = 100u * id;
    return item;
}

ui::PersonView made_up_person(u16 id, pcstr name)
{
    ui::PersonView person;
    person.id = id;
    person.name = name;
    person.attitude = ui::Attitude::Neutral;
    return person;
}

// The model as a game would leave it: what a mode does not use is empty.
ui::Inventory& lay_inventory(EMenuMode mode, bool things = true)
{
    ui::Inventory& inventory = ui::inventory();
    inventory.session = inventory.session + 1u;
    inventory.mode = mode;
    inventory.actor = made_up_person(PLAYER, "actor");
    inventory.partner = ui::PersonView{};
    inventory.box = shared_str{};
    inventory.barter = false;
    inventory.partner_money = std::nullopt;
    inventory.money = things ? 20460u : 0u;
    inventory.load = ui::LoadView{.weight = things ? 58.4f : 0.f, .most = 50.f, .walk = 50.f, .over = 75.f};
    inventory.their_load = ui::LoadView{};
    inventory.sell = ui::DealView{};
    inventory.buy = ui::DealView{};
    inventory.belt_most = 5u;
    inventory.belt_size = things ? 3u : 0u;
    inventory.theirs.Clear();
    inventory.sells.Clear();
    inventory.buys.Clear();
    inventory.belt.Clear();
    if (!things)
    {
        inventory.bag.Clear();
        inventory.slots.Clear();
        inventory.quick.Clear();
        return inventory;
    }

    ui::ItemView bandage = made_up_item(12, "bandage", {1, 1}, u8(EItemCategory::Medicine));
    bandage.stack = 1;
    ui::ItemView other_bandage = bandage;
    other_bandage.id = 13;
    ui::ItemView quest = made_up_item(14, "quest_item", {2, 1}, u8(EItemCategory::Misc));
    quest.quest = quest.refused = true;
    inventory.bag.Set({made_up_item(10, "wpn_sks", {5, 1}, u8(EItemCategory::Weapons), 0.58f),
        made_up_item(11, "wpn_vz61", {2, 1}, u8(EItemCategory::Weapons), 0.23f), bandage, other_bandage, quest});
    inventory.slots.Set({
        {.slot = ui::places::Second, .item = made_up_item(20, "wpn_ak74", {5, 2}, u8(EItemCategory::Weapons), 0.81f),
            .active = true},
        {.slot = ui::places::Outfit, .item = made_up_item(21, "exo_outfit", {2, 3}, u8(EItemCategory::Armour), 0.64f)},
        {.slot = ui::places::Helmet, .blocked = true},
    });
    inventory.belt.Set({made_up_item(30, "af_medusa", {1, 1}, u8(EItemCategory::Artefacts), 1.f)});
    inventory.quick.Set({{.index = 0, .section = "bandage", .item = bandage, .count = 2},
        {.index = 1, .section = "medkit", .item = made_up_item(ui::ItemView::NoObject, "medkit", {1, 1}, 0)}});
    return inventory;
}

void lay_loot(ui::List<ui::ItemView>& things, u16 first)
{
    things.Set({made_up_item(first, "wpn_pm", {2, 1}, u8(EItemCategory::Weapons), 0.4f),
        made_up_item(u16(first + 1), "conserva", {1, 1}, u8(EItemCategory::Food)),
        made_up_item(u16(first + 2), "ammo_9x18_fmj", {1, 1}, u8(EItemCategory::Weapons))});
}

CUIWindow* open_menu(EMenuMode mode)
{
    auto* const menu = xr_new<CUIActorMenu>();
    menu->SetMenuMode(mode);
    menu->Show(true);
    return menu;
}

void lay_trade(bool barter)
{
    ui::Inventory& inventory = lay_inventory(mmTrade);
    inventory.partner = made_up_person(OTHER, "trader");
    inventory.barter = barter;
    if (!barter)
        inventory.partner_money = 1500u;
    lay_loot(inventory.theirs, 40);
    lay_loot(inventory.sells, 50);
    lay_loot(inventory.buys, 60);
    inventory.sell = ui::DealView{.sum = 1700, .weight = 1.4f, .affordable = barter};
    inventory.buy = ui::DealView{.sum = 2400, .weight = 1.9f, .affordable = !barter};
}

CUIWindow* open_container(const u32 most)
{
    ui::Container& model = ui::container();
    xr_vector<ui::ItemView> inside{made_up_item(71, "bandage", {1, 1}, u8(EItemCategory::Medicine))};
    if (most > 1)
        inside.push_back(made_up_item(72, "medkit", {1, 1}, u8(EItemCategory::Medicine)));
    ui::ItemView look = made_up_item(70, "container", {2, 2}, u8(EItemCategory::Medicine));
    look.inside = u32(inside.size());
    ui::ItemView refused = made_up_item(74, "drug_booster", {1, 1}, u8(EItemCategory::Medicine));
    refused.refused = true;
    model.look = look;
    model.most = most;
    model.inside.Set(std::move(inside));
    model.fits.Set({made_up_item(73, "antirad", {1, 1}, u8(EItemCategory::Medicine)), refused});

    auto* const window = xr_new<CUIContainerWnd>();
    if (window->Init())
        window->Show(true);
    return window;
}
} // namespace

CUIWindow* make_container() { return open_container(5); }
CUIWindow* make_container_one() { return open_container(1); }

CUIWindow* make_inventory()
{
    lay_inventory(mmInventory);
    return open_menu(mmInventory);
}

CUIWindow* make_inventory_empty()
{
    lay_inventory(mmInventory, false);
    return open_menu(mmInventory);
}

CUIWindow* make_inventory_search()
{
    ui::Inventory& inventory = lay_inventory(mmDeadBodySearch);
    inventory.partner = made_up_person(OTHER, "body");
    inventory.their_load = ui::LoadView{.weight = 12.3f};
    lay_loot(inventory.theirs, 40);
    return open_menu(mmDeadBodySearch);
}

CUIWindow* make_inventory_box()
{
    ui::Inventory& inventory = lay_inventory(mmDeadBodySearch);
    inventory.box = "ui_st_box";
    inventory.their_load = ui::LoadView{.volume = 3.f, .volume_most = 40.f};
    return open_menu(mmDeadBodySearch);
}

CUIWindow* make_inventory_trade()
{
    lay_trade(false);
    return open_menu(mmTrade);
}

CUIWindow* make_inventory_barter()
{
    lay_trade(true);
    return open_menu(mmTrade);
}

CUIWindow* make_inventory_bench()
{
    lay_inventory(mmUpgrade);
    return open_menu(mmUpgrade);
}
