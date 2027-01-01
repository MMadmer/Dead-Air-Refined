// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Inventory.h"

class CUIActorMenu;
class CUIDragDropListEx;
class CUIStatic;
class CUIXml;
class ui_actor_state_wnd;

// What the player wears in CUIActorMenu, in every mode: the places on him, the belt, the quick slots, how he feels and
// what he is guarded from. A place the layout has no grid for shows its thing in the bag.
class CActorMenuOutfit
{
    CUIActorMenu& m_menu;
    ui_actor_state_wnd* m_state;

    // A grid's place in the window and before a technician, where only what he can work on is shown.
    struct SPlace
    {
        Fvector2 at, size, wear, percent; // wear: of the scale inside the grid; percent: of the number by the scale
        Ivector2 cell, cells;
        bool upright;
    };
    struct SGrid
    {
        CUIDragDropListEx* list;
        SPlace usual;
        std::optional<SPlace> bench;
    };
    xr_vector<SGrid> m_grids; // empty: the layout has no other places
    std::optional<Frect> m_bench_tools; // the narrow place of the row of tools
    bool m_at_bench{};

    void ReadGrid(CUIXml& xml, CUIDragDropListEx* list, pcstr node);
    void MoveAlong(CUIStatic* piece, const SPlace& from, const SPlace& to);
    void PlaceGrids(bool bench);
    void ShowSlots();
    void ShowBelt();

public:
    CActorMenuOutfit(CUIActorMenu& menu, CUIXml& xml);

    // After the row of tools has taken its place over the bag.
    void ReadBench(CUIXml& xml);
    void Bind(ui::Binder& shown);
    void ShowFor(EMenuMode mode);
    // Whether the side of the window is free for the list of the medicines that work.
    void RoomForEffects(bool room);
};
