// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a pair of materials sounds like: a step of the one on the other, a knock of the two, a break. The library of the
// materials spells the lists (SGameMtlPair::src_step and the others); the sounds stand here, by the pair's place in it.
#pragma once

#include "Sound.h"
#include "xrCore/AnyButLast.h"
#include "xrMaterialSystem/GameMtlLib.h"

struct PairSounds
{
    xr_vector<ref_sound> breaking;
    xr_vector<ref_sound> steps;
    xr_vector<ref_sound> collisions;
    AnyButLast collision_takes;

    // Of the sounds of a collision, when there are any.
    [[nodiscard]] ref_sound& next_collision() { return collisions[collision_takes.next(u32(collisions.size()))]; }
};

class MaterialSounds
{
    xr_vector<PairSounds> m_pairs;

public:
    // After the library is loaded, and before it is unloaded.
    void Load(const CGameMtlLibrary& library);
    void Unload();

    [[nodiscard]] PairSounds& of(const SGameMtlPair& pair) { return m_pairs[pair.GetPlace()]; }
};

extern MaterialSounds material_sounds;
