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
    void* callback_data{};
    SGameMtl* material{};
    u16 material_idx{};
    u16 bone{u16(-1)};
};

// A contact of two shapes, as the shape whose callback is called sees it: `own` is that shape. A callback reads what
// met, decides whether the two collide and may change how they do. It is called inside a step of the world, so it
// creates and destroys nothing there.
struct SPHContact
{
    enum EResponse : u8
    {
        // The two bodies push each other apart.
        respBoth,
        // The own body alone is pushed, the other one stands like the level.
        respOwn,
        // The same with a bounded force.
        respOwnLimited,
    };

    SPHContactSide own;
    SPHContactSide other;
    Fvector point;
    // Points out of the other shape into the own one.
    Fvector normal;

    // How the two collide.
    float depth;
    float friction;
    // How far the contact gives way under a unit of force: 0 is rigid.
    float softness;
    // The share of the depth that is removed in one step.
    float correction;
    EResponse response{respBoth};
    // A force along the normal that drives the two bodies apart in place of the contact.
    float push{};

    // The energy the two bodies lose if they stop along the normal, and the part the other body brings when the own
    // one is fixed.
    virtual float Energy() const = 0;
    virtual float OtherEnergy() const = 0;
    // The middle of the own shape: now and, if it is known, a step ago.
    virtual Fvector OwnPosition() const = 0;
    virtual bool OwnLastPosition(Fvector& position) const = 0;
    // A fast shape may have gone behind a triangle of the level already: the triangle's normal and the distance of the
    // shape's middle from its plane.
    virtual bool PassedPlane(Fvector& plane_normal, float& distance) const = 0;

protected:
    ~SPHContact() = default;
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

using ObjectContactCallbackFun = void(bool& do_collide, SPHContact& contact);
using ContactCallbackFun = void(const SPHLevelContact& contact);
