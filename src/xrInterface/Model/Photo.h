// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The photo mode (docs/dead-air/PHOTO_MODE.md): the pages of its panel and their rows, what the keys do and what lies over the
// picture.
#pragma once

#include "xrInterface/Model/ViewModel.h"

namespace ui
{
struct PhotoRow
{
    enum class Kind : u8
    {
        Scale,
        Choice,
        Switch,
        Act
    };

    u32 id{};
    Kind kind{};
    xr_string caption, words;
    float share{}; // of a scale; of a switch: whether it is on

    u32 key() const { return id; }
    bool operator==(const PhotoRow&) const = default;
};

// Of the screen, 0 to 1.
struct PhotoPoint
{
    float x{0.5f}, y{0.5f};
    bool operator==(const PhotoPoint&) const = default;
};

enum class PhotoGuides : u8
{
    None,
    Thirds,
    Golden,
    Centre
};

class Photo : public Model
{
public:
    Field<bool> panel{*this, true}; // the player has not put it away
    Field<bool> shooting{*this}; // the picture is taken: nothing may lie over it
    Field<u32> shots{*this}; // since the mode was opened
    Field<u32> page{*this};
    List<PhotoRow> rows{*this}; // of the page

    Field<bool> standing{*this, true}; // the world does not go
    Field<xr_string> pace{*this};
    Field<float> aspect{*this}; // the width of the picture to its height; 0: the whole screen
    Field<PhotoGuides> guides{*this};
    Field<bool> focused{*this}; // something is out of focus, and the mark says what is not
    Field<PhotoPoint> focus_at{*this};

    // The ids of the pages' names.
    Query<xr_vector<shared_str>> pages;

    Command<u32> choose_page;
    Command<u32, int> step; // the row, how many steps
    Command<u32, float> set; // the row, the share of its scale
    Command<u32> act;
    Command<PhotoPoint> focus;
    Command<> shoot, run_or_stop, reset, toggle_panel, close;
    Command<int> hasten; // the time, faster or slower
    Command<> next_pace;
};

Photo& photo();
} // namespace ui
