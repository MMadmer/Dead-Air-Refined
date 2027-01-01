// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the game tells its life what has happened. On the primary thread; whoever learns of something says it here at
// once and asks for nothing. While there is no life it is thrown away: the census tells who is there when it begins.
#pragma once

#include "xrLife/Facts.h"

class CSE_ALifeDynamicObject;
class CSE_ALifeOnlineOfflineGroup;

namespace LifeFacts
{
void Tell(life::fact::Any what);

// ---- what the registries of the simulation see (src/xrGame/alife/alife_simulator_base2.cpp and its neighbours) ------

void Registered(CSE_ALifeDynamicObject& object);
void Released(CSE_ALifeDynamicObject& object);
void Died(CSE_ALifeDynamicObject& object, u16 killer, life::Cause cause); // before the object leaves its squad
void Switched(CSE_ALifeDynamicObject& object, bool online);
// An online squad, or one a script leads: another vertex
void Moved(CSE_ALifeOnlineOfflineGroup& squad);

// ---- what CSE_ALifeTraderAbstract sees: the owner of a purse, a rank and a community --------------------------------

// Told as a change, so that it stands beside what the life has decided meanwhile. What the life does itself it knows.
void Paid(u16 object, u32 had, u32 has);
void Ranked(u16 object, int was, int is);
void Joined(u16 object, int community);
// RELATION_REGISTRY: what one community thinks of another.
void Related(int from, int to, int relation);

// ---- of src/xrGame/run/life_births.cpp alone ------------------------------------------------------------------------

// A birth the core asked for runs. Who is registered from Answering(intent) on is not told at once: Answering(0) ends
// it and tells them as they stand by then, each squad with the number of the intent in `answers`, then its people as
// Newborn.
void Answering(u32 intent);
[[nodiscard]] const xr_vector<u16>& Answers(); // the squads registered since, those that are gone again left out

// ---- of src/xrGame/run/life_game.cpp alone --------------------------------------------------------------------------

// Who of the people of the level saw that death: the creatures are of a higher layer, so the host says it.
using Eyes = void (*)(life::fact::Fell& fell);

void Open(Eyes eyes);
void Close();
[[nodiscard]] bool IsOpen();
// What was told since the last call, in its order.
void Take(xr_vector<life::Fact>& facts);
[[nodiscard]] const xr_vector<life::Fact>& Waiting();
// The births whose squad has nobody in it yet: such a squad is not told of.
[[nodiscard]] xr_vector<u32> Deserted();
// Everybody and everything there is, for the composition of a world and for a load (life::World::compose).
void Census(xr_vector<life::Fact>& facts);
// The speed of the Zone as it will be once what was told is entered: the published state lags behind.
[[nodiscard]] s32 SpeedToBe(const life::State& state);
// Counts whoever leaves the registry, so that a number handed out again is not taken for the one it belonged to:
// whether the object with this number has gone since the count stood so.
[[nodiscard]] u32 Releases();
[[nodiscard]] bool GoneSince(u16 object, u32 releases);
// What the scripts alone know of the squads: that a function of theirs chooses all the goals, and who goes with the
// player. Those for whom it changes are told of anew.
void Led(bool goals_are_foreign, xr_vector<u16> with_the_player);
} // namespace LifeFacts
