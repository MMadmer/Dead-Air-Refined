// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The debug menu (docs/dead-air/DEBUG_MENU.md): what its tabs list and what its buttons do. The rows and the deeds are the
// script's (dead_air_x64_debug_menu.script), asked for one tab and one row at a time: a tab holds thousands of them.
#pragma once

#include "xrInterface/Model/ViewModel.h"

#include <optional>

namespace ui
{
// The picture of somebody: a described texture, or a piece of a sheet.
struct DebugFace
{
    shared_str texture;
    Frect piece{}; // in pixels of the sheet; empty for a described texture
};

struct DebugTab
{
    xr_string id, caption;
};

struct DebugRow
{
    xr_string key; // the script's own name of it, given back to describe and act
    xr_string name, section;
    xr_string badge, note; // the right end: a state over a small note
    shared_str item; // the section of the thing in the picture
    DebugFace face;
    shared_str sign; // a kind of the shapes in place of a picture
    std::optional<bool> on; // it is switched on and off
    std::optional<bool> mark; // it may be marked, so that a deed is done to all the marked ones
    bool now{}, dead{}; // what is in force; who no longer lives
    u16 category{}; // from 1; 0: only among all of them
};

struct DebugTable
{
    bool all{true}; // the first category is all of them
    xr_vector<xr_string> categories;
    xr_vector<DebugRow> rows;
};

struct DebugCard
{
    struct Thing
    {
        shared_str section;
        int count{1};
    };
    struct Place
    {
        shared_str texture;
        Frect bounds{}; // of the texture, in metres
        Fvector2 at{};
    };

    xr_string title, sub, body;
    xr_string ammo; // the sections of its cartridges
    xr_string state; // what is true of it now, marked with a tick
    float weight{}; // kilograms; 0: nothing is said of it
    int packs{}; // of ammunition for each weapon of the set
    shared_str item;
    DebugFace face;
    std::optional<Place> place;
    xr_vector<Thing> things;

    xr_string choice[2];
    int choice_default{};
    bool counts{}, count_reset{};
    int count_min{1}, count_max{1}, count_default{1};
    int count_step{}; // 0: by one, by a tenth over ten
    xr_vector<xr_string> quick; // deeds abreast, four at most
    int quick_now{-1};          // which of them is so already
    xr_string buttons[3]; // the main one, the second, the third
};

// What was pressed: the buttons of the card, its quick deeds, the mark of the row.
namespace debug_press
{
constexpr int primary = 0, second = 1, third = 2, quick = 3, quick_most = 4, mark = quick + quick_most;
}

struct DebugAnswer
{
    xr_string said;
    bool rebuild{}, close{}, failed{};
};

struct Debug final : Model
{
    Query<xr_vector<DebugTab>> tabs;
    Query<DebugTable, const xr_string& /*tab*/> build;
    Query<DebugCard, const xr_string& /*tab*/, const xr_string& /*key*/> describe;
    Query<DebugAnswer, const xr_string& /*tab*/, const xr_string& /*key*/, int /*debug_press*/, int /*count*/, int /*choice*/> act;
};
Debug& debug();
} // namespace ui
