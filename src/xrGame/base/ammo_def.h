// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configuration says of a kind of ammunition, read once: a round of it, and the box it comes in.
#pragma once

#include "base/Cartridge.h"

// The material a bullet strikes with.
constexpr pcstr bullet_material = "objects" DELIMITER "bullet";

class AmmoDef
{
public:
    AmmoDef() = default;
    // Of a section that is not there: a round without a name, in no box.
    AmmoDef(const CInifile& ini, const shared_str& section);

    CCartridge round;
    float misfire_chance{};
    // What stands in a launcher for a round of it.
    shared_str rocket;

    u16 box_size{};
    float round_weight{};

    // The box has a weight or a price of its own, and those of the item are of one round.
    bool weighs_by_round{};
    bool costs_by_round{};
    float empty_weight{};
    u32 empty_cost{};
    // An empty box is worth keeping.
    bool keep_empty{};
};
