// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The upgrades of items as the configs describe them: what an item can have, in which order, and what is said of a config
// that is wrong. The golden is what the upgrade manager of version 1.7.0 made of the configs Dead Air itself shipped.
#include "xrCore/xrCore.h"

#include "xrGame/upgrade_graph.h"

#include "check.h"

#include <algorithm>
#include <format>
#include <map>
#include <string>

namespace
{
using Graph = UpgradeGraph;

std::string text_of(const shared_str& text) { return text ? text.c_str() : ""; }

u64 hash_of(const std::string& text)
{
    u64 hash = 0xcbf29ce484222325;
    for (const char c : text)
        hash = (hash ^ u8(c)) * 0x100000001b3;
    return hash;
}

std::string line_of(const Graph& graph, const Graph::Upgrade& upgrade)
{
    const Graph::Group& group = graph.group(upgrade.group);
    std::string text = std::format("{} [{}] {} {} {} {} {},{} {}", text_of(upgrade.id), text_of(group.id), text_of(upgrade.section),
        text_of(upgrade.icon), text_of(upgrade.name), text_of(upgrade.description), upgrade.cell.x, upgrade.cell.y, upgrade.known);
    for (const Graph::Call& call : {upgrade.precondition, upgrade.effect, upgrade.prerequisites})
        text += std::format(" {}({})", text_of(call.function), text_of(call.parameter));
    for (const Graph::Index property : upgrade.properties)
        text += ' ' + (property != Graph::none ? text_of(graph.property(property).id) : "-");
    text += " after";
    for (const Graph::Upgrade& parent : graph.upgrades(group.parents))
        text += std::format(" {}[{}]", text_of(parent.id), text_of(graph.group(parent.group).id));
    text += " beside";
    for (const Graph::Upgrade& member : graph.upgrades(group.members))
        text += ' ' + text_of(member.id);
    text += " opens";
    for (const Graph::Group& opened : graph.groups(upgrade.opens))
        text += ' ' + text_of(opened.id);
    return text + '\n';
}

// A group of two, the first of which opens another group.
constexpr const char* small_config = R"([upgrades_properties]
prop_weight

[prop_weight]
name = st_weight
icon = icon_weight
functor = words.weight

[wpn]
upgrades = gr_a
upgrade_scheme = scheme
installed_upgrades = up_other, up_nowhere

[wpn_other]
upgrades = gr_other
upgrade_scheme = scheme

[gr_a]
elements = up_a1, up_a2
[gr_b]
elements = up_b, up_broken
[gr_other]
elements = up_other

[up_base]
name = n
description = d
icon = i
section = changes
precondition_functor = f.pre
precondition_parameter = p
effect_functor = f.effect
effect_parameter = e
prereq_functor = f.before
prereq_params = b
effects =
property = prop_weight, prop_unknown
known = 1
scheme_index = 0, 0

[up_a1]:up_base
effects = gr_b
scheme_index = 0, 1
[up_a2]:up_base
scheme_index = 0, 2
[up_b]:up_base
scheme_index = 1, 0
[up_other]:up_base
[up_broken]
name = n

[changes]
cost = 1
)";
} // namespace

TEST(upgrades, the_original_games_upgrades_are_read_as_recorded)
{
    if (!tests::mount_game(true))
        return;
    string_path file;
    const CInifile ini(FS.update_path(file, "$game_config$", "system.ltx"));
    const tests::Stopwatch watch;
    const Graph graph(ini);
    printf("    %zu items, %zu upgrades in %.2f ms\n", graph.items().size(), graph.upgrades().size(), watch.ms());

    std::map<std::string, std::string> lines;
    for (const Graph::Property& property : graph.properties())
    {
        lines[std::format("property {}", text_of(property.id))] = std::format("{} {} {:08x} {}", text_of(property.name),
            text_of(property.icon), property.color, text_of(property.describe));
    }
    for (const Graph::Item& item : graph.items())
    {
        std::string text;
        for (const Graph::Upgrade& upgrade : graph.upgrades(item.upgrades))
            text += line_of(graph, upgrade);
        lines[std::format("item {}", text_of(item.section))] =
            std::format("{} {} {:016x}", text_of(item.scheme), item.upgrades.count, hash_of(text));
    }
    std::string text;
    for (const auto& [name, line] : lines)
        text += name + '\t' + line + '\n';
    tests::golden("upgrades/original.txt", text);
}

TEST(upgrades, a_group_opens_after_its_upgrade_and_takes_one)
{
    tests::set_settings(small_config);
    const Graph graph(*pSettings);
    const Graph::Item* item = graph.find_item("wpn");
    CHECK(item && item->upgrades.count == 3);
    const Graph::Upgrade* first = graph.find("up_a1");
    const Graph::Upgrade* second = graph.find("up_a2");
    const Graph::Upgrade* opened = graph.find("up_b");
    CHECK(first && second && opened);
    if (!item || !first || !second || !opened)
        return;

    const xr_vector<shared_str> none, with_first{"up_a1"}, with_second{"up_a2"};
    CHECK(graph.fit(*first, none) == Graph::Fit::Free);
    CHECK(graph.fit(*opened, none) == Graph::Fit::Closed);
    CHECK(graph.fit(*opened, with_first) == Graph::Fit::Free);
    CHECK(graph.fit(*second, with_first) == Graph::Fit::Taken);
    // The configs open a group by the group of its upgrade: another one of that group does as well.
    CHECK(graph.fit(*opened, with_second) == Graph::Fit::Free);

    CHECK(graph.find_cell(*item, Ivector2{0, 2}) == second);
    CHECK(!graph.find_cell(*item, Ivector2{5, 5}));
    CHECK(graph.path_to(*opened) == (xr_vector<const Graph::Upgrade*>{opened, first}));
}

TEST(upgrades, a_wrong_config_is_named_and_the_rest_works)
{
    tests::set_settings(small_config);
    const Graph graph(*pSettings);
    CHECK(!graph.find("up_broken"));
    const auto said = [&](std::string_view section, std::string_view word)
    {
        return std::ranges::any_of(graph.problems(), [&](const std::string& problem)
        {
            return problem.find(section) != std::string::npos && problem.find(word) != std::string::npos;
        });
    };
    CHECK(said("[up_broken]", "description"));
    CHECK(said("[up_a1]", "prop_unknown"));
    CHECK(said("[wpn]", "up_nowhere"));

    // An upgrade an item comes with may be of an item that is read after it.
    const Graph::Item* item = graph.find_item("wpn");
    CHECK(item && item->own.count == 1);
    for (const Graph::Upgrade& own : graph.upgrades(item->own))
        CHECK(own.id == "up_other");
}
