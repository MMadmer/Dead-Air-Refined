// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The PDA itself, apart from its pages (PdaPages.h) and its map (Map.h): the clock, the glass, the device in the player's
// hands and the page of a module. The game's side fills it (xrGame/interface/sources/PdaSource.cpp).
#pragma once

#include "xrInterface/Model/ViewModel.h"

#include <optional>

class CUIPdaLayout;
class CUIWindow;

namespace ui
{
// The file that describes a module's own interface of the PDA.
struct PdaPageFile
{
    shared_str module, path;
};

class Pda final : public Model
{
public:
    Field<shared_str> time{*this}; // hours and minutes
    Field<shared_str> date{*this}; // in numbers

    // The glass shows nothing: there is no charge, or the interference is more than the device stands.
    Field<bool> dark{*this};
    // In hundredths, up to where the glass goes dark.
    Field<int> interference{*this};

    // The player opened it or put it away.
    Command<bool> shown;
    // A section is about to be shown: what the scripts prepare for it, and their own page for it if they have one.
    Query<CUIWindow*, const shared_str&> script_page;
    Command<const shared_str&> opened;
    // The layouts are about to be read anew for another canvas, so the pages of the scripts are of the past.
    Command<> canvas_changed;

    // The device in the player's hands. The queries tell whether it answered: otherwise the PDA is a window.
    Query<bool> toggle_device, hide_device;
    Query<bool> at_face; // and has the input
    Command<> lower;
    Command<const Fvector2&> push_stick;
    Command<> press_stick;

    // The module whose page the PDA has, if there is one.
    Query<std::optional<PdaPageFile>> page_file;
    Command<CUIPdaLayout*> page_lives; // null: it is gone
    // The look of the marks of the map while the page lives: a patch of map_spots.xml of the module.
    Command<pcstr, const shared_str&> dress_marks;
    Command<const xr_string&, const xr_string&, int> page_act; // an act of the scripts, its item and row
    // What stands for a {name} in the words of the page.
    Query<std::optional<shared_str>, const xr_string&> word;
    Command<const xr_string&, const xr_string&> keep_word;
};
Pda& pda();
} // namespace ui
