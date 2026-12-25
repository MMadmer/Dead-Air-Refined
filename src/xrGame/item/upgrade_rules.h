// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/upgrade_graph.h"

class CInventoryItem;

// inv_upgrades_log: a line for every upgrade that is installed or refused.
extern int g_upgrades_log;

// The upgrades of the running game. The graph gives way to another one when the settings are read again: whoever keeps
// pointers into it keeps the graph as well.
const std::shared_ptr<const UpgradeGraph>& upgrade_graph();
void read_upgrade_graph();

// What an item and the scripts make of the graph. Of the main thread.
namespace upgrades
{
enum class State : u8
{
    Free, // can be installed now
    Unknown,
    Installed,
    Closed, // an upgrade before it is missing
    Taken, // another one of its group is installed
    Quest, // the scripts ask for something else first
    Refused, // the scripts say no
};

State state(const CInventoryItem& item, const UpgradeGraph::Upgrade& upgrade);
bool can_add(const CInventoryItem& item, const shared_str& upgrade);
bool can_install(const CInventoryItem& item, const shared_str& upgrade);

// Without the conditions and the effects of the scripts.
bool add(CInventoryItem& item, const shared_str& upgrade);
bool install(CInventoryItem& item, const shared_str& upgrade);
// The item of a saved game, or a new one: what it comes with, then what it was given.
void restore(CInventoryItem& item, std::span<const shared_str> saved);

// What the scripts ask for before the upgrade, as a text for the player.
pcstr prerequisites(const UpgradeGraph::Upgrade& upgrade);
// What the upgrades of these sections, divided by commas, give of the property; an empty text for nothing.
pcstr description(const UpgradeGraph::Property& property, pcstr sections);

// inv_upgrades_hierarchy: the graph, or an item's part of it, as text.
void log(pcstr item_section);
// inv_upgrades_cur_item: how each upgrade of the item stands.
void log(CInventoryItem& item);
// inv_upgrades_check: everything in the graph that cannot work, with the sections and the functions by name.
void check();
} // namespace upgrades
