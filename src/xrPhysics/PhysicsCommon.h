#pragma once

#include "DisablingParams.h"
#include "PhysicsExternalCommon.h"

#include "xrCore/Tuning.h"

// What a body is that is told nothing else.
struct FreeBodies
{
    float gravity;
    float fastest, fastest_turn, slowed, turn_slowed, air, turn_air; // Solver::Air
    float mire;
    shared_str material;
    float thinnest, lost_under, has_room, wakes_beside, blast_aside;

    void Read(const Tuning::Section& in)
    {
        in(gravity, "gravity");
        in(fastest, "fastest", 0.f);
        in(fastest_turn, "fastest_turn", 0.f);
        in(slowed, "slowed", 1.f);
        in(turn_slowed, "turn_slowed", 1.f);
        in(air, "air", 0.f);
        in(turn_air, "turn_air", 0.f);
        in(mire, "mire", 0.f);
        in(material, "material");
        in(thinnest, "thinnest", 0.001f);
        in(lost_under, "lost_under", 0.f);
        in(has_room, "has_room", 0.f);
        in(wakes_beside, "wakes_beside", 0.f);
        in(blast_aside, "blast_aside", 0.f);
    }
};
inline const Tuning::Table<FreeBodies> g_free_bodies{"engine_free_bodies"};

extern float fixed_step; // s
extern float phTimefactor; // how much faster the time of the physics goes than that of the game
