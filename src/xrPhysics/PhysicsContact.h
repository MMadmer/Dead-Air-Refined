// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

class CPHCharacter;
class IPhysicsShellHolder;
struct SGameMtl;
namespace CDB
{
class TRI;
}

// One of the two shapes of a contact.
struct SPHContactSide
{
    // False for the triangles of the level: they belong to nobody and carry the material alone.
    bool shape{};
    IPhysicsShellHolder* holder{};
    // The character the shape is a part of.
    CPHCharacter* character{};
    SGameMtl* material{};
    u16 material_idx{};
    u16 bone{u16(-1)};
};

// A point where two shapes have met, as a listener of one of them hears of it once the step is over: `own` is the shape
// of the listener. What moved then is told as it was before the two acted on each other. How the two meet, the bodies
// say by rules (ContactRules.h).
struct SPHContactEvent
{
    SPHContactSide own;
    SPHContactSide other;
    Fvector point;
    // Points out of the other shape into the own one.
    Fvector normal;
    float depth;
    // The two bodies lose it if they stop along the normal, J.
    float energy;
    // The part of it the other body brings when the own one stands.
    float other_energy;
    // The middle of the own shape where the two met: of a fast one, before it went through what it met.
    Fvector own_middle;
};

// A contact of a body with a triangle of the level.
struct SPHLevelContact
{
    CDB::TRI* triangle;
    SPHContactSide body;
    Fvector point;
    // Points out of the level into the body.
    Fvector normal;
    float depth;
    // The speed of the body's point along the normal by the root of the body's mass.
    float impact;
};

using ContactEventFun = void(const SPHContactEvent& contact);
using ContactCallbackFun = void(const SPHLevelContact& contact);
