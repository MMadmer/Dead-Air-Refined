// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/BenchScreens.h"

#include "xrInterface/Views/Inventory/UIBenchQuestion.h"
#include "xrInterface/Views/Inventory/UIInventoryUpgradeWnd.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
shared_str told(pcstr id) { return StringTable().translate(id); }

shared_str bench_id(int column, int row)
{
    string32 id;
    xr_sprintf(id, "up_%d_%d", column, row);
    return id;
}

ui::UpgradeView bench_node(int column, int row, std::initializer_list<int> after, ui::UpgradeState state)
{
    ui::UpgradeView upgrade;
    upgrade.id = bench_id(column, row);
    upgrade.name = told("st_up_auto_a1_name");
    upgrade.description = told("st_up_auto_a1_descr");
    upgrade.picture = "ui_inGame2_upgrade_AKM_74_2_1";
    upgrade.column = column;
    upgrade.row = row;
    upgrade.group = upgrade.id;
    for (const int parent : after)
        upgrade.after.push_back(bench_id(column - 1, parent));
    upgrade.state = state;
    if (state != ui::UpgradeState::Installed && state != ui::UpgradeState::Unknown)
        upgrade.price = 3700;
    upgrade.affordable = state != ui::UpgradeState::Money;
    if (state == ui::UpgradeState::Refused)
        upgrade.refusal = told("st_upgr_condlist");
    upgrade.effects = {
        {.property = "prop_recoil", .words = "-10 %", .value = "-10 %", .percent = 10, .way = -1, .good = 1},
        {.property = "prop_weight", .words = "+0.1", .value = "+0.1", .way = 1, .good = -1},
        {.property = "prop_autofire", .words = told("st_auto_fire")},
    };
    return upgrade;
}

void lay_bench(ui::Workshop& model, bool upgrades)
{
    ui::PersonView technician;
    technician.id = 1;
    technician.name = told("bar_visitors_stalker_mechanic_name");
    technician.attitude = ui::Attitude::Neutral;
    model.technician = technician;

    ui::BenchView bench;
    bench.item.id = 2;
    bench.item.section = "wpn_ak74";
    bench.item.name = told("st_wpn_ak74");
    bench.item.size = {5, 2};
    bench.span = {290.f, 117.f};
    bench.scheme = upgrades ? "upgrade_scheme_ak74" : "";
    bench.condition = 63;
    bench.faults = bench.repair = true;
    model.bench = bench;
}

ui::Workshop& tree_bench()
{
    static ui::Workshop s_bench;
    lay_bench(s_bench, true);
    using enum ui::UpgradeState;
    xr_vector<ui::UpgradeView> upgrades{bench_node(0, 0, {}, Installed), bench_node(1, 0, {0}, Installed),
        bench_node(1, 1, {0}, Taken), bench_node(2, 0, {0, 1}, Free), bench_node(0, 1, {}, Money),
        bench_node(1, 2, {1}, Closed), bench_node(2, 1, {2}, Tools), bench_node(0, 2, {}, Refused),
        bench_node(1, 3, {2}, Unknown)};
    // The two of the first branch exclude each other.
    upgrades[2].group = upgrades[1].group;
    s_bench.upgrades.Set(std::move(upgrades));
    return s_bench;
}

CUIWindow* show_bench(ui::Workshop& model)
{
    auto* const panel = xr_new<CUIInventoryUpgradeWnd>(model);
    panel->Show(panel->Init());
    return panel;
}

CUIWindow* show_question(const ui::BenchQuestion& question)
{
    auto* const window = xr_new<CUIBenchQuestion>(tree_bench());
    CUIXml xml;
    if (xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "inventory_bench.xml", false))
    {
        window->Init(xml, "question");
        window->Ask(question);
    }
    return window;
}
} // namespace

CUIWindow* make_bench() { return show_bench(tree_bench()); }

CUIWindow* make_bench_large()
{
    static ui::Workshop s_bench;
    lay_bench(s_bench, true);
    xr_vector<ui::UpgradeView> upgrades;
    for (int column = 0; column < 5; ++column)
    {
        for (int row = 0; row < 14; ++row)
        {
            upgrades.push_back(column ? bench_node(column, row, {row}, ui::UpgradeState::Closed) :
                bench_node(column, row, {}, ui::UpgradeState::Free));
        }
    }
    s_bench.upgrades.Set(std::move(upgrades));
    return show_bench(s_bench);
}

CUIWindow* make_bench_plain()
{
    static ui::Workshop s_bench;
    lay_bench(s_bench, false);
    return show_bench(s_bench);
}

CUIWindow* make_bench_empty()
{
    static ui::Workshop s_bench;
    return show_bench(s_bench);
}

CUIWindow* make_bench_install()
{
    return show_question(
        {.words = told("st_upgrade_install"), .note = told("st_workshop_stays"), .upgrade = bench_id(2, 0)});
}

CUIWindow* make_bench_repair() { return show_question({.words = told("ui_inv_repair")}); }

CUIWindow* make_bench_refusal() { return show_question({.words = told("st_workshop_no_repair"), .refusal = true}); }
