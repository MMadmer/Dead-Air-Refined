// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who decides (LIFE.md, 4): the life, where the function that stands there says what the base content says, and the
// function where somebody wrote another. Found by the text of the function and of all it reaches by name, never by who
// wrote it.
#pragma once

#include "xrCore/xr_types.h"

namespace LifeDecisions
{
enum class Decision : u8 // the rows of dead_air_x64_life_decisions.ltx have these names in small letters
{
    SquadTurn,
    SquadGoal,
    MayGo,
    HowGood,
    PlaceTurn,
    Job,
    Road,
    OnlineBorder,
    PlaceOwner,
    FarFight,
    Emission,
    News,
    SaleOfPeople,
    TaskTarget,
    Count
};

// Before the first script of a machine is read: names the scripts whose texts are to be kept (ScriptText::Keep). Called
// with what the engine gives to the scripts.
void Begin();
// After the scripts of the game are loaded and before anything of the simulation runs: compares, puts the facades of
// dead_air_x64_life.script in the place of what is base text, and says one line for each decision a script holds.
void Settle();
void End();

[[nodiscard]] pcstr NameOf(Decision decision);
[[nodiscard]] bool HeldByScript(Decision decision);
// Where the function that holds it stands: "file:line", empty when the life decides.
[[nodiscard]] pcstr Holder(Decision decision);
// Whether "<script>.<function>" says what the base content says and nobody has replaced it: the rows of [repairs] of
// dead_air_x64_life_decisions.ltx. A fault of the base content is put right under this answer alone (LIFE.md, 10).
[[nodiscard]] bool IsBase(pcstr function);
// Looks whether a function under one of the names was replaced since; a few of them a call, all within a second.
void Watch();
} // namespace LifeDecisions
