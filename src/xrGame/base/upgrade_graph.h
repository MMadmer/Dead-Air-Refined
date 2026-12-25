// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_hash_map.h"

#include <array>
#include <ranges>
#include <span>

// The upgrades of items as the configs describe them. An item's section names a scheme and groups of upgrades; an item
// takes one upgrade of a group, and an upgrade opens further groups. Read once and never changed.
class UpgradeGraph
{
public:
    using Index = u16;
    static constexpr Index none = u16(-1);

    // A function of the scripts and the parameter the configs give it.
    struct Call
    {
        shared_str function;
        shared_str parameter;
    };

    // A part of the graph's list of numbers.
    struct Links
    {
        u32 first{};
        u32 count{};
    };

    // What upgrades improve: a line of an item's card.
    struct Property
    {
        shared_str id;
        shared_str name; // an id of a string
        shared_str icon;
        u32 color{};
        shared_str describe; // the function that words what upgrades give
    };

    struct Upgrade
    {
        shared_str id;
        shared_str name, description; // ids of strings
        shared_str icon;
        shared_str section; // the keys of the item it changes
        Call precondition, effect, prerequisites;
        std::array<Index, 4> properties{none, none, none, none};
        Ivector2 cell{}; // of the item's scheme
        Index group{none};
        Links opens; // groups
        bool known{};
    };

    struct Group
    {
        shared_str id;
        Links members;
        Links parents; // the upgrades that open it
    };

    struct Item
    {
        shared_str section;
        shared_str scheme;
        Links upgrades; // all it can ever have, each group after the upgrade that opens it
        Links own; // those it comes with
    };

    // What the groups say of one more upgrade.
    enum class Fit : u8
    {
        Free,
        Closed, // an upgrade that opens its group is missing
        Taken, // the item has another one of its group
    };

public:
    explicit UpgradeGraph(const CInifile& ini);

    // Null when the configs have none of the name.
    const Item* find_item(const shared_str& section) const;
    const Upgrade* find(const shared_str& upgrade) const;
    const Property* find_property(const shared_str& property) const;
    // Null for a cell that the item leaves empty.
    const Upgrade* find_cell(const Item& item, Ivector2 cell) const;

    const Upgrade& upgrade(Index index) const { return m_upgrades[index]; }
    const Group& group(Index index) const { return m_groups[index]; }
    const Property& property(Index index) const { return m_properties[index]; }
    auto upgrades(Links links) const
    {
        return numbers(links) | std::views::transform([this](Index index) -> const Upgrade& { return m_upgrades[index]; });
    }
    auto groups(Links links) const
    {
        return numbers(links) | std::views::transform([this](Index index) -> const Group& { return m_groups[index]; });
    }

    std::span<const Item> items() const { return m_items; }
    std::span<const Upgrade> upgrades() const { return m_upgrades; }
    std::span<const Property> properties() const { return m_properties; }

    // Whether one of the installed upgrades is of the group.
    bool has_group(std::span<const shared_str> installed, Index group) const;
    Fit fit(const Upgrade& upgrade, std::span<const shared_str> installed) const;
    // The upgrade and everything that comes before it.
    xr_vector<const Upgrade*> path_to(const Upgrade& upgrade) const;

    // What the configs say wrong, a sentence each. A definition that lacks what it has to have is left out.
    std::span<const std::string> problems() const { return m_problems; }

private:
    class Reader;

    std::span<const Index> numbers(Links links) const { return {m_numbers.data() + links.first, links.count}; }

    xr_vector<Item> m_items;
    xr_vector<Group> m_groups;
    // One for each place in a group. An id stands for the first place that names it.
    xr_vector<Upgrade> m_upgrades;
    xr_vector<Property> m_properties;
    xr_vector<Index> m_numbers;

    xr_flat_hash_map<shared_str, Index> m_item_of;
    xr_flat_hash_map<shared_str, Index> m_upgrade_of;
    xr_flat_hash_map<shared_str, Index> m_property_of;

    std::vector<std::string> m_problems;
};
