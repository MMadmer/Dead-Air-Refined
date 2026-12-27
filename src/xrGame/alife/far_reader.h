// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Reads the simulation for whoever shows those who are far away (docs/dead-air/EFFECTS.md, "Life beyond the online radius").
// It holds nothing by which the simulation could be changed, and calls nothing that finds, chooses or notes anything there:
// tools/check/layers.py knows the names that have no place here.
#pragma once

#include "xrCrowd/FarReport.h"

class CALifeSimulator;

class FarReader
{
    const CALifeSimulator& m_alife;

public:
    struct Fire
    {
        u16 id;
        Fvector place;
    };

    explicit FarReader(const CALifeSimulator& alife) : m_alife(alife) {}

    bool reads(const CALifeSimulator* alife) const { return &m_alife == alife; }

    // As a Source of the far life answers. A member is where the server has him, and stands.
    u32 discover(u16& after, u32 most, std::span<u16> found) const;
    bool read(u16 id, crowd::far_life::Report& report) const;
    u16 squad_of(u16 member) const;
    u32 members(u16 id, std::span<crowd::far_life::Member> found) const;
    crowd::far_life::Look look(u16 member) const;

    // The smart terrain a member belongs to, or no_one.
    u16 terrain(u16 member) const;
    // The player, as the simulation switches by him.
    Fvector player() const;
    float online_distance() const;
    // Of the level, all there are.
    xr_vector<Fire> camp_fires() const;
};
