// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The quick slots after the fourth: a module asks for them in its mod.ltx ([quick_slots], xrXms/xms_actions.h;
// docs/dead-air/MODDING.md, "Quick slots"). The base game's record of the player holds the first four, this one the others.
#pragma once

#include "alife/save_components.h"
#include "base/ModApi.h"

namespace ModApi
{
extern const Part quick_slots; // xms.quick_slots
}

// What lies in them is kept with the module that asked for them gone, too.
class QuickSlots final : public SaveComponents::State
{
public:
    QuickSlots(u16 player, pcstr section);
    ~QuickSlots();

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;

    // Of the player in this game: the four of the base game and those the modules add to them.
    static size_t Count();

private:
    bool m_kept{}; // the save has a record of them: it stays, for the module may be back with other ones to begin with
};
