// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What people and mutants make of their enemies and what a mutant sets about, for the handlers of mods (base/ModEvents.h).
// No script runs within a mind: all of it is told at the end of the frame, and costs the read of a flag while nobody listens.
#pragma once

class CEntityAlive;

namespace MindEvents
{
// None is null.
void person_enemy(const CEntityAlive& person, const CEntityAlive* enemy, const CEntityAlive* before);
void person_sees(const CEntityAlive& person, const CEntityAlive& enemy); // and has made him out, not a blink later again
void person_lost(const CEntityAlive& person, const CEntityAlive& enemy);

void mutant_enemy(const CEntityAlive& mutant, u16 enemy, u16 before); // u16(-1): none
void mutant_skill(const CEntityAlive& mutant, const shared_str& skill);
} // namespace MindEvents
