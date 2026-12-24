// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ContactRules.h"

namespace Solver
{
// Null for an index the game's materials do not have: what a broken level or a module says.
inline const SGameMtl* known_material(u32 index)
{
    return index < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(u16(index)) : nullptr;
}

// Whether a surface of the level holds a body whose own material is `own`, by the rules of the body.
inline bool ground_holds(const SGameMtl& ground, const SGameMtl* own, const SPHContactRules& rules)
{
    const auto stops_actor = [](const SGameMtl& material) { return material.Flags.test(SGameMtl::flActorObstacle); };
    return !ground.Flags.test(SGameMtl::flPassable) || rules.all_obstacles ||
        (rules.actor_obstacles && (stops_actor(ground) || (own && stops_actor(*own))));
}
} // namespace Solver
