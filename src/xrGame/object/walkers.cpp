// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/walkers.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/entity_alive.h"
#include "object/Entity.h"
#include "object/PhysicsShellHolder.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
struct Walkers
{
    float reach, walks_from;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(walks_from, "walks_from");
    }
};
const Tuning::Table<Walkers> g_walkers{"engine_walkers"};
} // namespace

std::span<const Walker> walkers_near()
{
    static xr_vector<Walker> walkers;
    static xr_vector<IGameObject*> nearest;
    static u32 found_at = u32(-1);
    if (found_at == Device.dwFrame)
        return walkers;
    found_at = Device.dwFrame;

    walkers.clear();
    nearest.clear();
    // Nobody walks while the game is paused.
    if (Device.fTimeDelta <= EPS_S)
        return walkers;
    Level().ObjectSpace.GetNearest(nearest, Device.vCameraPosition, g_walkers->reach, nullptr);
    for (IGameObject* object : nearest)
    {
        CEntityAlive* alive = object->cast_entity_alive();
        if (!alive || !alive->g_Alive())
            continue;
        CCharacterPhysicsSupport* support = alive->character_physics_support();
        if (!support || !support->movement())
            continue;
        Fvector velocity = support->movement()->GetVelocity();
        velocity.y = 0.f;
        if (velocity.square_magnitude() > _sqr(g_walkers->walks_from))
            walkers.push_back({object->Position(), velocity});
    }
    return walkers;
}
