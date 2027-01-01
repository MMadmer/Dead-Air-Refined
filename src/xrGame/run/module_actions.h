// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The actions of the modules' manifests (xrXms/xms_actions.h) in the game: they are given to the bindings once, and their
// functions run when the game has the keys, which is never while a window, a text field or the pause has them.
#pragma once

#include "base/ModApi.h"
#include "xrEngine/xr_level_controller.h"

namespace ModuleActions
{
// [actions] and [quick_slots] of every module that is on. Before the texts and the settings of the player are read.
void Register();

// True: the action is a module's, and nobody else is to hear of the press.
bool Press(EGameActions action);
// The key of such a press is let go.
void Release(EGameActions action);
} // namespace ModuleActions

namespace ModApi
{
extern const Part actions; // xms.actions
}
