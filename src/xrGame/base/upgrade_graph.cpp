// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/upgrade_graph.h"

#include "xrCore/XMS/xms_core.h"

#include <format>

class UpgradeGraph::Reader
{
public:
    Reader(UpgradeGraph& graph, const CInifile& ini) : m_graph(graph), m_ini(ini) {}
    void read();

private:
    using List = xr_vector<Index>;

    UpgradeGraph& m_graph;
    const CInifile& m_ini;
    xr_flat_hash_map<shared_str, Index> m_group_of;
    xr_vector<List> m_members, m_parents; // of a group
    xr_vector<List> m_opens; // of an upgrade

    void problem(const shared_str& section, const std::string& text);
    shared_str text(const shared_str& section, pcstr key) const { return m_ini.r_string(section, key); }
    // Whether the section is there with everything it cannot do without.
    bool complete(const shared_str& section, std::span<const pcstr> keys);
    bool has_room(const shared_str& section, size_t count);

    void property(const shared_str& id);
    void item(const shared_str& section);
    // Those an item comes with, by name: they may be of another item's groups.
    List installed(const shared_str& section);
    // The parent is the upgrade that opens the group, or none for an item's own groups.
    Index group(const shared_str& id, Index parent);
    List groups(const shared_str& names, Index parent);
    Index upgrade(const shared_str& id, Index group);
    // An upgrade after what is in the list, with everything it opens.
    void gather(Index upgrade, List& list) const;
    Links put(const List& list);
};

namespace
{
template <typename Function>
void for_each_name(const shared_str& names, Function&& function)
{
    if (!names)
        return;
    xr_string buffer(names.size() + 1, '\0');
    const int count = _GetItemCount(names.c_str());
    for (int i = 0; i < count; ++i)
    {
        if (const shared_str name = _GetItem(names.c_str(), i, buffer.data(), u32(buffer.size())); name.size())
            function(name);
    }
}

void add_once(xr_vector<u16>& list, u16 index)
{
    if (index != UpgradeGraph::none && std::ranges::find(list, index) == list.end())
        list.push_back(index);
}
} // namespace

void UpgradeGraph::Reader::problem(const shared_str& section, const std::string& text)
{
    const XMS::Module* module = XMS::ModuleOfSection(section);
    m_graph.m_problems.push_back(
        module ? std::format("[{}] of the module {}: {}", section.c_str(), module->id.c_str(), text) :
                 std::format("[{}]: {}", section.c_str(), text));
}

bool UpgradeGraph::Reader::complete(const shared_str& section, std::span<const pcstr> keys)
{
    if (!m_ini.section_exist(section))
        return problem(section, "the section is not there"), false;

    std::string missing;
    for (const pcstr key : keys)
    {
        if (!m_ini.line_exist(section, key))
            missing += std::format("{}{}", missing.empty() ? "" : ", ", key);
    }
    if (missing.empty())
        return true;
    problem(section, "left out, it does not say " + missing);
    return false;
}

bool UpgradeGraph::Reader::has_room(const shared_str& section, size_t count)
{
    if (count < none)
        return true;
    problem(section, "left out, there are too many");
    return false;
}

void UpgradeGraph::Reader::property(const shared_str& id)
{
    static constexpr pcstr keys[] = {"name", "icon", "functor"};
    const Index index = Index(m_graph.m_properties.size());
    if (!complete(id, keys) || !has_room(id, index) || !m_graph.m_property_of.try_emplace(id, index).second)
        return;

    m_graph.m_properties.push_back({
        .id = id,
        .name = text(id, "name"),
        .icon = text(id, "icon"),
        .color = m_ini.line_exist(id, "color") ? m_ini.r_color(id.c_str(), "color") : color_rgba(255, 255, 255, 255),
        .describe = text(id, "functor"),
    });
}

UpgradeGraph::Index UpgradeGraph::Reader::upgrade(const shared_str& id, Index group)
{
    static constexpr pcstr keys[] = {"name", "description", "icon", "section", "precondition_functor",
        "precondition_parameter", "effect_functor", "effect_parameter", "prereq_functor", "prereq_params", "effects",
        "property", "scheme_index"};
    const Index index = Index(m_graph.m_upgrades.size());
    if (!complete(id, keys) || !has_room(id, index))
        return none;

    Upgrade made{
        .id = id,
        .name = text(id, "name"),
        .description = text(id, "description"),
        .icon = text(id, "icon"),
        .section = text(id, "section"),
        .precondition = {text(id, "precondition_functor"), text(id, "precondition_parameter")},
        .effect = {text(id, "effect_functor"), text(id, "effect_parameter")},
        .prerequisites = {text(id, "prereq_functor"), text(id, "prereq_params")},
        .cell = m_ini.r_ivector2(id.c_str(), "scheme_index"),
        .group = group,
        .known = m_ini.line_exist(id, "known") && m_ini.r_bool(id.c_str(), "known"),
    };
    const shared_str properties = text(id, "property");
    for (size_t i = 0; i < made.properties.size() && properties; ++i)
    {
        string256 name;
        _GetItem(properties.c_str(), int(i), name);
        if (!name[0])
            continue;
        const Property* found = m_graph.find_property(name);
        // The upgrades that came with the game have the word misspelled.
        if (!found && !xr_strcmp(name, "prop_night_vsision"))
            found = m_graph.find_property("prop_night_vision");
        if (found)
            made.properties[i] = Index(found - m_graph.m_properties.data());
        else
            problem(id, std::format("there is no property {}", name));
    }

    m_graph.m_upgrades.push_back(made);
    m_graph.m_upgrade_of.try_emplace(id, index);
    m_opens.emplace_back();
    m_opens[index] = groups(text(id, "effects"), index);
    return index;
}

UpgradeGraph::Index UpgradeGraph::Reader::group(const shared_str& id, Index parent)
{
    static constexpr pcstr keys[] = {"elements"};
    if (const auto known = m_group_of.find(id); known != m_group_of.end())
    {
        if (known->second != none)
            add_once(m_parents[known->second], parent);
        return known->second;
    }

    const Index index = Index(m_graph.m_groups.size());
    const bool made = complete(id, keys) && has_room(id, index);
    m_group_of.emplace(id, made ? index : none);
    if (!made)
        return none;

    m_graph.m_groups.push_back({.id = id});
    m_members.emplace_back();
    add_once(m_parents.emplace_back(), parent);
    for_each_name(text(id, "elements"), [&](const shared_str& name)
    {
        const Index member = upgrade(name, index);
        add_once(m_members[index], member);
    });
    return index;
}

UpgradeGraph::Reader::List UpgradeGraph::Reader::groups(const shared_str& names, Index parent)
{
    List list;
    for_each_name(names, [&](const shared_str& name) { add_once(list, group(name, parent)); });
    return list;
}

void UpgradeGraph::Reader::gather(Index upgrade, List& list) const
{
    if (std::ranges::find(list, upgrade) != list.end())
        return;
    list.push_back(upgrade);
    for (const Index opened : m_opens[upgrade])
    {
        for (const Index member : m_members[opened])
            gather(member, list);
    }
}

UpgradeGraph::Links UpgradeGraph::Reader::put(const List& list)
{
    const Links links{u32(m_graph.m_numbers.size()), u32(list.size())};
    m_graph.m_numbers.insert(m_graph.m_numbers.end(), list.begin(), list.end());
    return links;
}

void UpgradeGraph::Reader::item(const shared_str& section)
{
    const auto says = [&](pcstr key) { return m_ini.line_exist(section, key) && m_ini.r_string(section, key); };
    if (!says("upgrades") || !says("upgrade_scheme") || !has_room(section, m_graph.m_items.size()))
        return;

    List upgrades;
    for (const Index first : groups(text(section, "upgrades"), none))
    {
        for (const Index member : m_members[first])
            gather(member, upgrades);
    }
    m_graph.m_item_of.emplace(section, Index(m_graph.m_items.size()));
    m_graph.m_items.push_back({section, text(section, "upgrade_scheme"), put(upgrades)});
}

UpgradeGraph::Reader::List UpgradeGraph::Reader::installed(const shared_str& section)
{
    List list;
    if (!m_ini.line_exist(section, "installed_upgrades"))
        return list;
    for_each_name(text(section, "installed_upgrades"), [&](const shared_str& name)
    {
        if (const Upgrade* found = m_graph.find(name))
            list.push_back(Index(found - m_graph.m_upgrades.data()));
        else
            problem(section, std::format("comes with an upgrade that is not there: {}", name.c_str()));
    });
    return list;
}

void UpgradeGraph::Reader::read()
{
    static const shared_str list = "upgrades_properties";
    if (m_ini.section_exist(list))
    {
        for (const CInifile::Item& line : m_ini.r_section(list).Data)
            property(line.first);
    }
    for (const auto* section : m_ini.sections())
        item(section->Name);

    // The lists grow until the last section is read.
    for (Group& group : m_graph.m_groups)
    {
        const size_t index = &group - m_graph.m_groups.data();
        group.members = put(m_members[index]);
        group.parents = put(m_parents[index]);
    }
    for (Upgrade& upgrade : m_graph.m_upgrades)
        upgrade.opens = put(m_opens[&upgrade - m_graph.m_upgrades.data()]);
    for (Item& item : m_graph.m_items)
        item.own = put(installed(item.section));
}

UpgradeGraph::UpgradeGraph(const CInifile& ini) { Reader(*this, ini).read(); }

const UpgradeGraph::Item* UpgradeGraph::find_item(const shared_str& section) const
{
    const auto found = m_item_of.find(section);
    return found != m_item_of.end() ? &m_items[found->second] : nullptr;
}

const UpgradeGraph::Upgrade* UpgradeGraph::find(const shared_str& upgrade) const
{
    const auto found = m_upgrade_of.find(upgrade);
    return found != m_upgrade_of.end() ? &m_upgrades[found->second] : nullptr;
}

const UpgradeGraph::Property* UpgradeGraph::find_property(const shared_str& property) const
{
    const auto found = m_property_of.find(property);
    return found != m_property_of.end() ? &m_properties[found->second] : nullptr;
}

const UpgradeGraph::Upgrade* UpgradeGraph::find_cell(const Item& item, Ivector2 cell) const
{
    for (const Upgrade& upgrade : upgrades(item.upgrades))
    {
        if (upgrade.cell.x == cell.x && upgrade.cell.y == cell.y)
            return find(upgrade.id);
    }
    return nullptr;
}

bool UpgradeGraph::has_group(std::span<const shared_str> installed, Index group) const
{
    return std::ranges::any_of(installed, [&](const shared_str& id)
    {
        const Upgrade* upgrade = find(id);
        return upgrade && upgrade->group == group;
    });
}

UpgradeGraph::Fit UpgradeGraph::fit(const Upgrade& upgrade, std::span<const shared_str> installed) const
{
    const Group& group = m_groups[upgrade.group];
    for (const Upgrade& parent : upgrades(group.parents))
    {
        if (!has_group(installed, parent.group))
            return Fit::Closed;
    }
    for (const Upgrade& member : upgrades(group.members))
    {
        if (&member != &upgrade && std::ranges::find(installed, member.id) != installed.end())
            return Fit::Taken;
    }
    return Fit::Free;
}

xr_vector<const UpgradeGraph::Upgrade*> UpgradeGraph::path_to(const Upgrade& upgrade) const
{
    xr_vector<const Upgrade*> path{&upgrade};
    for (size_t i = 0; i < path.size(); ++i)
    {
        for (const Upgrade& parent : upgrades(m_groups[path[i]->group].parents))
        {
            if (std::ranges::find(path, &parent) == path.end())
                path.push_back(&parent);
        }
    }
    return path;
}
