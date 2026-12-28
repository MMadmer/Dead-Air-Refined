// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Tells of those who are far away (docs/dead-air/EFFECTS.md, "Life beyond the online radius"): where the life has them
// and what they are about there (alife/life_view.h), and what the simulation knows of whoever goes by a script's order
// or alone. It holds nothing by which either could be changed, and calls nothing that finds, chooses or notes anything
// there: tools/check/layers.py knows the names that have no place here.
#pragma once

#include "xrCrowd/FarReport.h"

class CALifeSimulator;

namespace life
{
struct Seat;
}

class FarReader final : public crowd::far_life::Source
{
    const CALifeSimulator& m_alife;
    xr_vector<std::pair<u32, shared_str>> m_ways; // the patrol ways of the level by the CRC-32 of the name

public:
    struct Fire
    {
        u16 id;
        Fvector place;
    };

    // For the level that is up.
    explicit FarReader(const CALifeSimulator& alife);

    u32 discover(u16& after, u32 most, std::span<u16> found) const override;
    bool read(u16 id, crowd::far_life::Report& report) const override;
    u16 squad_of(u16 member) const override;
    u32 members(u16 id, std::span<crowd::far_life::Member> found) const override;
    crowd::far_life::Look look(u16 member) const override;

    // The player, as the simulation switches by him.
    Fvector player() const;
    float online_distance() const;
    // Of the level, all there are.
    xr_vector<Fire> camp_fires() const;

private:
    void sit_down(crowd::far_life::Member& member, u16 place) const;
    u32 node_by_now(const life::Seat& seat, u32 since) const;
};
