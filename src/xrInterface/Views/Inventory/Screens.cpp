// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Inventory/BenchScreens.h"
#include "xrInterface/Views/Inventory/InventoryScreens.h"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
CUIWindow* make_inventory_hotkeys()
{
    auto* const panel = xr_new<CUIInventoryHotkeysPanel>();
    CUIXml menu;
    menu.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu.xml", false);
    if (panel->Init(menu))
    {
        panel->Fill(SInventoryHotkey::Inventory);
        panel->Show(true);
    }
    return panel;
}

constexpr SScreen inventory_screens[] = {
    {"bench", "inventory_bench.xml", make_bench},
    {"bench_large", "inventory_bench.xml", make_bench_large},
    {"bench_plain", "inventory_bench.xml", make_bench_plain},
    {"bench_empty", "inventory_bench.xml", make_bench_empty},
    {"bench_install", "inventory_bench.xml", make_bench_install},
    {"bench_repair", "inventory_bench.xml", make_bench_repair},
    {"bench_refusal", "inventory_bench.xml", make_bench_refusal},
    {"container", "actor_menu_container.xml", make_container},
    {"container_one", "actor_menu_container.xml", make_container_one},
    {"inventory", "actor_menu.xml", make_inventory},
    {"inventory_empty", "actor_menu.xml", make_inventory_empty},
    {"inventory_search", "actor_menu.xml", make_inventory_search},
    {"inventory_box", "actor_menu.xml", make_inventory_box},
    {"inventory_trade", "actor_menu.xml", make_inventory_trade},
    {"inventory_barter", "actor_menu.xml", make_inventory_barter},
    {"inventory_bench", "actor_menu.xml", make_inventory_bench},
    {"inventory_hotkeys", "actor_menu_hotkeys.xml", make_inventory_hotkeys},
};
} // namespace

extern const std::span<const SScreen> g_screens_inventory;
const std::span<const SScreen> g_screens_inventory{inventory_screens};
