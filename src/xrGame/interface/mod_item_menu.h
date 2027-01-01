// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows that modules add to the menu of a thing: [item_menu] of a mod.ltx (xrXms/xms_interface.h) and xms.item_menu of a
// script (docs/dead-air/MODDING.md). They live in the state of Lua, and a function of theirs that fails ends nothing else.
#pragma once

#include "base/ModApi.h"

class CScriptGameObject;

namespace ModApi
{
extern const Part item_menu; // xms.item_menu
}

namespace mod_item_menu
{
struct Row
{
    int id{};
    xr_string caption; // text or the id of a string
};
// Of a thing of this section and kind (XMS::ThingKinds), in the order they were added in.
[[nodiscard]] xr_vector<Row> rows(pcstr section, pcstr kind, CScriptGameObject* thing);
// The row was chosen for a stack of `count`. One that is gone does nothing.
void choose(int id, CScriptGameObject* thing, u32 count);
} // namespace mod_item_menu
