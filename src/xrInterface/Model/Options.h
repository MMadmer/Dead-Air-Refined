// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/ViewModel.h"

#include <optional>

namespace ui
{
// The kinds of marks the maps of a game show; they are kept in its save.
struct MapMarks
{
    bool caches{}, people{}, side_tasks{}, places{};

    bool operator==(const MapMarks&) const = default;
};

// The options: what of the game they show and change besides the commands of the console.
struct Options final : Model
{
    Field<bool> playing{*this}; // there is a game, with things of its own to set
    Field<MapMarks> marks{*this};
    Command<const MapMarks&> show_marks;

    // The windows of the game are made anew in the colours chosen now.
    Command<> rebuild;
    // A thing of the samples the colours are shown on, by its section: there may be no game yet.
    Query<std::optional<ItemView>, const shared_str&> sample;

    // Said by the window: a pane of it is a hole, and what lies behind is the level itself, still, drawn with what the
    // player is setting. The last frame it was so.
    u32 level_seen{};
};

Options& options();
} // namespace ui
