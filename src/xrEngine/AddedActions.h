// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The actions that modules add to those of the game (docs/dead-air/MODDING.md, "Actions"). They are bound, saved, shown and
// looked up by name like any other; only their numbers stand apart, so that a new action of the game never moves one.
#pragma once

#include "xrEngine/xr_level_controller.h"

#include <array>

namespace AddedActions
{
inline constexpr u32 FirstId = 1024; // the mark of an action in a text has room for 4095
inline constexpr size_t Most = 256;
inline constexpr size_t MostName = 63;
inline constexpr size_t OwnQuickSlots = 4; // of the game
static_assert(kNOTBINDED < FirstId);

using Keys = std::array<keyboard_key*, bindtypes_count>;

// The key of that name for the place of the binding: the first two are of the keyboard and the mouse, the last is a button or
// a trigger of the gamepad. Null: there is none such.
keyboard_key* KeyFor(pcstr name, size_t place);

// Of its row in the key settings: each is a text or the id of one.
struct Look
{
    xr_string caption, hint, group;
};

// Before the texts and the settings of the player are read. kNOTBINDED: the name is taken or too long, or there is no room.
EGameActions Add(pcstr name, const Keys& by_default, Look look);
void Clear();

size_t Count();
game_action& At(size_t index);
const Keys& DefaultKeys(size_t index);
const Look& LookOf(size_t index);
game_action* Find(pcstr name);
} // namespace AddedActions

// The action that uses the quick slot, counted from 0: the first four are the game's own, the others are added with the slots.
// kNOTBINDED: nobody added it.
EGameActions QuickUseAction(size_t slot);
// -1: the action is another one.
int QuickUseSlot(EGameActions action);
