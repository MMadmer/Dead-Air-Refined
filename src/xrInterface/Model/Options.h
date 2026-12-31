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

// The ready sets of colours for the picture: the strings of their names and the one whose numbers stand now, if any.
struct PictureColors
{
    xr_vector<shared_str> names;
    int chosen{-1};

    bool operator==(const PictureColors&) const = default;
};

// The options: what of the game they show and change besides the commands of the console.
struct Options final : Model
{
    Field<bool> playing{*this}; // there is a game, with things of its own to set
    Field<MapMarks> marks{*this};
    Command<const MapMarks&> show_marks;

    Field<PictureColors> colors{*this};
    Command<int> choose_colors;

    // The windows of the game are made anew in the colours chosen now.
    Command<> rebuild;
    // A thing of the samples the colours are shown on, by its section: there may be no game yet.
    Query<std::optional<ItemView>, const shared_str&> sample;
};

Options& options();
} // namespace ui
