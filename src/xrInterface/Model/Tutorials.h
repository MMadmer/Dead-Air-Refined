// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a scene of game_tutorials.xml asks of the game it plays over. The scenes come without a level as well: the films
// of the start, the credits.
#pragma once

#include "xrInterface/Model/ViewModel.h"

struct pureFrame;

namespace ui
{
struct Tutorials final : Model
{
    Command<pureFrame*, bool> each_frame; // the scene wants every frame of the game, or no more

    Query<bool> in_game; // a level with its interface is there
    // A window of the game lies over the scene: the inventory, the PDA, a talk, the way to another level.
    Query<bool> covered;

    Command<pcstr> open_pda; // at the page a scene names; an empty name closes it
    Command<> close_pda;
    Command<> go_back; // what the key of the way back does in the game: closes a window or opens the main menu
};
Tutorials& tutorials();
} // namespace ui
