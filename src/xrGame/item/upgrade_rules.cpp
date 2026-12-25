// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "item/upgrade_rules.h"

#include "item/inventory_item.h"
#include "xrScriptEngine/script_function.hpp"

int g_upgrades_log = 0;

namespace upgrades
{
namespace
{
using Upgrade = UpgradeGraph::Upgrade;

std::shared_ptr<const UpgradeGraph> s_graph;

// Functions of the scripts by the names the configs give them.
template <typename TResult>
class ConfigFunctions
{
public:
    using Function = CScriptFunction<TResult>;

    // Null when the scripts have no such function.
    Function* look(const shared_str& name) { return called(name).look(); }

    // The same, and the first who asks for a missing one is named in the log.
    Function* find(const shared_str& name, const shared_str& section)
    {
        Named& named = called(name);
        Function* function = named.look();
        if (!function && !std::exchange(named.reported, true))
            Msg("! [%s] names a function that the scripts do not have: [%s]", section.c_str(), name.c_str());
        return function;
    }

private:
    struct Named
    {
        explicit Named(const shared_str& name) : path(path_of(name)), function(path.c_str()) {}

        static xr_string path_of(const shared_str& name)
        {
            const xr_string text = name.size() ? name.c_str() : "";
            return text.find('.') != xr_string::npos ? text : "_G." + text;
        }
        Function* look() { return function.find() ? &function : nullptr; }

        xr_string path;
        Function function;
        bool reported{};
    };

    xr_node_hash_map<shared_str, Named> m_functions;

    Named& called(const shared_str& name) { return m_functions.try_emplace(name, name).first->second; }
};

ConfigFunctions<int> s_preconditions;
ConfigFunctions<void> s_effects;
ConfigFunctions<pcstr> s_texts;

void run_effect(const Upgrade& upgrade, bool loading)
{
    if (const auto* effect = s_effects.find(upgrade.effect.function, upgrade.id))
        (*effect)(upgrade.effect.parameter.c_str(), upgrade.section.c_str(), loading ? 1 : 0);
}

const Upgrade* find(const CInventoryItem& item, const shared_str& id)
{
    const Upgrade* upgrade = s_graph->find(id);
    if (!upgrade)
        Msg("! There is no upgrade [%s] for [%s]", id.c_str(), item.m_section_id.c_str());
    return upgrade;
}

bool change(CInventoryItem& item, const Upgrade& upgrade)
{
    if (item.install_upgrade(upgrade.section.c_str()))
        return true;
    Msg("! Upgrade [%s] is not installed: its section [%s] has nothing for [%s]", upgrade.id.c_str(),
        upgrade.section.c_str(), item.m_section_id.c_str());
    return false;
}

// What does not depend on the scripts or on the groups.
State state_of_its_own(const CInventoryItem& item, const Upgrade& upgrade)
{
    if (!upgrade.known)
        return State::Unknown;
    return item.has_upgrade(upgrade.id) ? State::Installed : State::Free;
}

pcstr name_of(State state)
{
    switch (state)
    {
    case State::Free: return "can be installed";
    case State::Unknown: return "is not known";
    case State::Installed: return "is installed already";
    case State::Closed: return "needs another one before it";
    case State::Taken: return "has another one of its group in its place";
    case State::Quest: return "needs something else first";
    default: return "is refused by the scripts";
    }
}

xr_string ids(auto&& definitions)
{
    xr_string text;
    for (const auto& definition : definitions)
    {
        if (!text.empty())
            text += ", ";
        text += definition.id.c_str();
    }
    return text;
}

void log_item(const UpgradeGraph::Item& item)
{
    Msg("[%s] with the scheme [%s]", item.section.c_str(), item.scheme.c_str());
    for (const Upgrade& upgrade : s_graph->upgrades(item.upgrades))
    {
        const UpgradeGraph::Group& group = s_graph->group(upgrade.group);
        Msg("    %s of %s at %d,%d; after: %s; opens: %s", upgrade.id.c_str(), group.id.c_str(), upgrade.cell.x,
            upgrade.cell.y, ids(s_graph->upgrades(group.parents)).c_str(), ids(s_graph->groups(upgrade.opens)).c_str());
    }
}
} // namespace

State state(const CInventoryItem& item, const Upgrade& upgrade)
{
    if (const State own = state_of_its_own(item, upgrade); own != State::Free)
        return own;

    State groups = State::Free;
    switch (s_graph->fit(upgrade, item.upgardes()))
    {
    case UpgradeGraph::Fit::Closed: groups = State::Closed; break;
    case UpgradeGraph::Fit::Taken: groups = State::Taken; break;
    default: break;
    }

    const auto* precondition = s_preconditions.find(upgrade.precondition.function, upgrade.id);
    if (!precondition)
        return State::Refused;
    switch ((*precondition)(upgrade.precondition.parameter.c_str(), upgrade.section.c_str()))
    {
    case 0: return groups;
    case 1: return State::Refused;
    case 2: return groups == State::Free ? State::Quest : groups;
    default: return State::Free;
    }
}

bool can_add(const CInventoryItem& item, const shared_str& id)
{
    const Upgrade* upgrade = find(item, id);
    return upgrade && state_of_its_own(item, *upgrade) == State::Free;
}

bool can_install(const CInventoryItem& item, const shared_str& id)
{
    const Upgrade* upgrade = find(item, id);
    return upgrade && state(item, *upgrade) == State::Free;
}

bool add(CInventoryItem& item, const shared_str& id)
{
    const Upgrade* upgrade = find(item, id);
    if (!upgrade || state_of_its_own(item, *upgrade) != State::Free || !change(item, *upgrade))
        return false;
    item.add_upgrade(upgrade->id, false);
    return true;
}

bool install(CInventoryItem& item, const shared_str& id)
{
    const Upgrade* upgrade = find(item, id);
    if (!upgrade)
        return false;

    const State now = state(item, *upgrade);
    if (now != State::Free)
    {
        if (g_upgrades_log)
            Msg("- Upgrade [%s] of [%s] %s", id.c_str(), item.m_section_id.c_str(), name_of(now));
        return false;
    }

    item.pre_install_upgrade(upgrade->section.c_str());
    if (!change(item, *upgrade))
        return false;
    run_effect(*upgrade, false);
    item.add_upgrade(upgrade->id, false);
    if (g_upgrades_log)
        Msg("# Upgrade [%s] of [%s] is installed", id.c_str(), item.m_section_id.c_str());
    return true;
}

void restore(CInventoryItem& item, std::span<const shared_str> saved)
{
    // Its conditions were met when it was installed.
    const auto put = [&](const Upgrade& upgrade)
    {
        if (!change(item, upgrade))
            return;
        run_effect(upgrade, true);
        item.add_upgrade(upgrade.id, true);
    };

    if (const UpgradeGraph::Item* own = s_graph->find_item(item.m_section_id))
    {
        for (const Upgrade& upgrade : s_graph->upgrades(own->own))
            put(upgrade);
    }
    for (const shared_str& id : saved)
    {
        if (const Upgrade* upgrade = find(item, id))
            put(*upgrade);
    }
}

pcstr prerequisites(const Upgrade& upgrade)
{
    const auto* text = s_texts.find(upgrade.prerequisites.function, upgrade.id);
    const pcstr words = text ? (*text)(upgrade.prerequisites.parameter.c_str(), upgrade.section.c_str()) : nullptr;
    return words ? words : "";
}

pcstr description(const UpgradeGraph::Property& property, pcstr sections)
{
    const auto* text = s_texts.find(property.describe, property.id);
    const pcstr words = text ? (*text)(sections, property.id.c_str()) : nullptr;
    return words ? words : "";
}

void log(pcstr item_section)
{
    if (item_section && item_section[0])
    {
        if (const UpgradeGraph::Item* item = s_graph->find_item(item_section))
            log_item(*item);
        else
            Msg("! [%s] has no upgrades", item_section);
        return;
    }
    for (const UpgradeGraph::Item& item : s_graph->items())
        log_item(item);
}

void log(CInventoryItem& item)
{
    const UpgradeGraph::Item* def = s_graph->find_item(item.m_section_id);
    Msg("[%s] has %zu upgrades", item.m_section_id.c_str(), item.upgardes().size());
    if (!def)
        return;
    for (const Upgrade& upgrade : s_graph->upgrades(def->upgrades))
    {
        Msg("    %s %s%s", upgrade.id.c_str(), name_of(state(item, upgrade)),
            item.verify_upgrade(upgrade.section.c_str()) ? "" : "; its section has nothing for the item");
    }
}

void check()
{
    u32 found = 0;
    const auto say = [&](const std::string& sentence)
    {
        ++found;
        Msg("! %s", sentence.c_str());
    };
    const auto look = [&](auto& functions, const shared_str& name, const shared_str& section)
    {
        if (!functions.look(name))
            say(make_string("[%s] names a function that the scripts do not have: [%s]", section.c_str(), name.c_str()));
    };

    for (const std::string& problem : s_graph->problems())
        say(problem);
    for (const UpgradeGraph::Property& property : s_graph->properties())
        look(s_texts, property.describe, property.id);
    for (const Upgrade& upgrade : s_graph->upgrades())
    {
        look(s_preconditions, upgrade.precondition.function, upgrade.id);
        look(s_effects, upgrade.effect.function, upgrade.id);
        look(s_texts, upgrade.prerequisites.function, upgrade.id);
        if (!pSettings->section_exist(upgrade.section) || !pSettings->line_count(upgrade.section))
            say(make_string("[%s] changes nothing: its section [%s] is empty or not there", upgrade.id.c_str(), upgrade.section.c_str()));
        if (const Upgrade* first = s_graph->find(upgrade.id); first != &upgrade)
        {
            say(make_string("[%s] is in two places: in [%s] and in [%s]", upgrade.id.c_str(),
                s_graph->group(first->group).id.c_str(), s_graph->group(upgrade.group).id.c_str()));
        }
    }
    for (const UpgradeGraph::Item& item : s_graph->items())
    {
        for (const Upgrade& upgrade : s_graph->upgrades(item.upgrades))
        {
            if (const Upgrade* first = s_graph->find_cell(item, upgrade.cell); first->id != upgrade.id)
            {
                say(make_string("[%s] has two upgrades at %d,%d of its scheme: [%s] and [%s]", item.section.c_str(),
                    upgrade.cell.x, upgrade.cell.y, first->id.c_str(), upgrade.id.c_str()));
            }
        }
    }
    Msg("%s %zu items, %zu upgrades: %u problems", found ? "!" : "-", s_graph->items().size(), s_graph->upgrades().size(), found);
}
} // namespace upgrades

const std::shared_ptr<const UpgradeGraph>& upgrade_graph() { return upgrades::s_graph; }

void read_upgrade_graph()
{
    upgrades::s_graph = std::make_shared<const UpgradeGraph>(*pSettings);
    for (const std::string& problem : upgrades::s_graph->problems())
        Msg("! %s", problem.c_str());
}
