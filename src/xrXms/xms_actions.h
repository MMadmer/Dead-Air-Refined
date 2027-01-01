// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What a manifest says of the player's keys: [actions] with [action.<name>], and [quick_slots]. Only read and checked here;
// the game gives the actions their keys (xrEngine/AddedActions.h) and runs them (xrGame/run/module_actions.h).
// Contract: docs/dead-air/MODDING.md, "Actions" and "Quick slots".

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

#include <string_view>

namespace XMS
{
// A [actions] line `name = <script>.<function>` and its [action.<name>] section.
struct ModuleAction
{
    xr_string name;     // as the manifest spells it; the game takes [a-z0-9_] only
    xr_string function; // <script>.<function>; empty when only [action.<name>] names it
    xr_string caption;  // its row in the key settings: text or a string table id; empty: the name
    xr_string hint;     // the same of its hint
    xr_string group;    // the group of rows it stands in: text or a string table id; empty: the module's own
    xr_string keys[3];  // by default: the key, the other key, the gamepad's button
    bool release{};     // the function hears of the release as well
};

struct QuickSlotsDecl
{
    static constexpr u32 Stock = 4; // what the game has of its own
    static constexpr u32 Most = 10;

    u32 count{};                       // 0: the module asks for none
    xr_string keys[Most], pads[Most]; // by default, by the slot from 0; those of the game's own stay empty
};

// The longest name of an action: "<module>.<name>", as the bindings and the settings of the player have it.
inline constexpr size_t MostActionName = 63;
xr_string ActionName(pcstr module, const ModuleAction& action);

// One line of the manifest. What is wrong with it is told in the log with the module and the key, and left out.
void ReadActionLine(xr_vector<ModuleAction>& actions, pcstr key, pcstr value, pcstr module);
void ReadActionKey(xr_vector<ModuleAction>& actions, pcstr action, pcstr key, const xr_string& value, pcstr module);
void ReadQuickSlotsKey(QuickSlotsDecl& slots, pcstr key, pcstr value, pcstr module);

// Why the game does not take the action, null: it does.
pcstr WhyRefused(pcstr module, const ModuleAction& action);

// "<script>.<function>", two names of Lua and nothing else.
bool NamesFunction(std::string_view spec);
} // namespace XMS
