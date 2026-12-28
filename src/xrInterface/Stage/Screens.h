// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The screens of the game, each a row: what it is called, the layout it is made of and how it is made. Whatever walks through
// all of them - the test that opens every screen without a level, the console's dar_ui_audit - reads this table.
#pragma once

#include <span>

class CUIWindow;

struct SScreen
{
    pcstr name;
    pcstr layout; // of configs/ui
    // Builds the window over its models as they are, with no game behind them.
    CUIWindow* (*make)();
};

// Of every group of views, in the order of the groups.
std::span<const std::span<const SScreen>> Screens();
