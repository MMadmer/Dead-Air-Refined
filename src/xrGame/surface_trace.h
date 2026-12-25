// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

class IGameObject;
struct SGameMtl;

// Where a ray has met the level or the shape of an object's bone.
struct SurfaceHit
{
    float range{};
    Fvector point{};
    Fvector normal{0.f, 1.f, 0.f}; // of the surface, towards where the ray came from
    u16 material{u16(-1)};
    int triangle{-1};      // of the level,
    IGameObject* object{}; // or the object
};

// What a triangle of the level has to let the ray through for.
enum class SurfaceTrace
{
    Foot,  // what stops nobody but the player
    Thing, // what a body passes: leaves, water
};

// The nearest surface on the way. A thing passes through the player's own body too while it is not drawn, seen from the
// eyes. For the thread of the frame.
bool trace_surface(SurfaceTrace who, const Fvector& from, const Fvector& dir, float range, const IGameObject* ignore,
    SurfaceHit& hit);
