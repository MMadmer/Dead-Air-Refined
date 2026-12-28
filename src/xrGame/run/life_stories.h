// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The stories people tell each other over the air (docs/dead-air/STORIES.md): one file for each, `*.storyasset`, the
// plain data the other assets of modules are written in. Those of the game lie under gamedata\stories, a module keeps
// its own anywhere. They are read anew whenever a life begins, so an edit needs no more than a load of a save.
#pragma once

#include "alife/life_view.h"

#include "xrLife/Rules.h"

#include <functional>

namespace LifeStories
{
struct Source
{
    xr_string id;   // of the module it lies in, empty for the game's
    xr_string file; // as the faults name it; without its folders and its extension it is the name of the story
    xr_string text;
};

// The stories, remarks, terms, effects and stirs of `rules`, whose other rows are there already. A file with a fault is
// left out whole, and the fault names it.
void Read(life::Rules& rules, std::span<const Source> sources, xr_vector<xr_string>& faults);
// Of the game that runs and of its modules.
void Read(life::Rules& rules, xr_vector<xr_string>& faults);

// What stands under a name of Rules::texts, in the language given and in the page of its letters; without that language
// in English, then in Russian.
[[nodiscard]] xr_string Text(std::string_view name, std::string_view language);
struct Ear // whoever reads a line
{
    xr_string language;
    xr_string player;                                 // his name
    // Asked only when the line speaks of it; empty: there is nothing to say of it.
    std::function<xr_string(life::Index place, life::Index vertex)> where; // in words; without a place the vertex
    std::function<xr_string(life::Serial who, u32 good)> thing;   // the dearest of a kind he has with him, by its name
    std::function<xr_string(life::Serial who)> arm;               // what he shoots with, one of the `cases` of a part
};
// The line as it is read: names, places and numbers are put in.
[[nodiscard]] xr_string Say(const LifeView::World& world, const life::Said& said, const Ear& ear);
// What who wrote it says of it to the player's face: `face` of its story when he comes, `thanks` when it is done; empty
// when the file has no such words.
[[nodiscard]] xr_string Aside(const LifeView::World& world, const life::Said& said, pcstr which, const Ear& ear);
} // namespace LifeStories
