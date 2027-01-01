// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/ViewModel.h"
#include "xrSound/Sound.h"

namespace ui
{
// What a list says of a save.
struct SaveLine
{
    enum class State : u8
    {
        Reading, // what it begins with has not been read yet
        Whole,
        Damaged,
    };
    State state{};
    shared_str title; // in words; empty: the name the player gave it
    shared_str level; // the id of a string; empty: nobody knows
    shared_str written; // the day and the hour, the year when it is not this one
    bool pictured{};

    bool operator==(const SaveLine&) const = default;
};

// The main menu, the menu of the pause and of the death, and the windows of the saves.
struct Menu final : Model
{
    Field<bool> saves{*this}; // there is something to load
    Field<bool> last{*this}; // there is what the line of the last save loads
    Field<bool> blocked{*this}; // the installation cannot start a game
    Field<shared_str> notice{*this}; // of the mods that switched the updates off, in words
    Field<shared_str> alarm{*this}; // of the installation, the id of a string

    // The page of the layout the menu opens with, and the line of the difficulty the game has now.
    Query<pcstr> page, difficulty;
    // Of a save by its name; asked again while it says Reading.
    Query<SaveLine, pcstr> save;

    // The music of the layout, or what the modules play in its place: it begins once the menu is seen.
    Command<const SoundMusicList&> music;
    Command<> mods, report;
    // Of the menu of the pause: both take the player back to the game at once.
    Command<> quick_save, photo;
};

Menu& menu();
} // namespace ui
