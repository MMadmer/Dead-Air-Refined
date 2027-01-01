// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The handlers of mods on a hit that a living body is about to take (base/ModEvents.h): npc_on_before_hit and
// monster_on_before_hit. They may change it or refuse it.
#pragma once

class CEntityAlive;
struct SHit;

namespace BeforeHit
{
// Somebody listens to the hits on people.
[[nodiscard]] bool people_heard();

// False: a handler refused the hit. Nobody is asked about the dead.
[[nodiscard]] bool person_takes(const CEntityAlive& person, SHit& hit);
[[nodiscard]] bool mutant_takes(const CEntityAlive& mutant, SHit& hit);
} // namespace BeforeHit
