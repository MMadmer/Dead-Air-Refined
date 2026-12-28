// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What data say of a person, a squad, a species and a terrain without a word written for the life (LIFE.md, 5 and 7,
// 8.1). Never a list of names: each answer follows from what the thing has.
#pragma once

#include "xrLife/Facts.h"
#include "xrLife/Map.h"
#include "xrLife/Rules.h"

class CSE_ALifeHumanAbstract;
class CSE_ALifeOnlineOfflineGroup;
class CSE_ALifeSmartZone;
class CInifile;

namespace LifeEvidence
{
// The row of a community or a species by its section or name; none8 when there is none. They are remembered by the
// pointer of the string, so asking is a look-up.
[[nodiscard]] u8 Community(const life::Rules& rules, shared_str name);
// Of a creature's section or of a squad of beasts
[[nodiscard]] u8 Family(const life::Rules& rules, shared_str section);
[[nodiscard]] u8 SquadKind(const life::Rules& rules, shared_str squad_section);
// Of a squad's section: the community or the family it brings, and how strong its beasts are.
struct Brings
{
    u8 community = life::none8, family = life::none8, strength = 0;
};
[[nodiscard]] Brings SquadBrings(const life::Rules& rules, shared_str squad_section);

[[nodiscard]] life::fact::PersonHere Person(const life::Rules& rules, const life::Map& map,
    CSE_ALifeHumanAbstract& person);

// Kinds of a place, its room and bounds out of its section and its seats, which are there already.
void Place(const life::Rules& rules, const life::Map& map, const CSE_ALifeSmartZone& terrain, life::Place& place);

void Forget(); // what was remembered: the settings were read again

// ---- for the host of the life ---------------------------------------------------------------------------------------

// How a name of the settings becomes a row. The readers of src/xrGame/run/life_rules.h lie above this layer, so
// life_game.cpp hands them over before anything is asked here.
struct Readers
{
    u8 (*family)(const life::Rules& rules, const CInifile& settings, pcstr section);
    u8 (*community)(const life::Rules& rules, const CInifile& settings, pcstr squad);
    u8 (*squad_kind)(const life::Rules& rules, const CInifile& settings, pcstr squad);
    u8 (*calling)(const life::Rules& rules, const CInifile& settings, pcstr section, pcstr mark);
    life::Communities (*source)(const life::Rules& rules, const CInifile& settings, pcstr terrain);
    xr_string (*region)(const CInifile& settings, pcstr terrain, pcstr level);
    bool (*neutral)(const CInifile& settings, pcstr terrain);
    bool (*never_falls)(const CInifile& settings, pcstr terrain);
    bool (*radio)(const CInifile& settings, pcstr item);
};
void Learn(const Readers& readers);

// A squad as it stands, without its people. Whether functions of scripts choose its goal, whether it goes with the
// player and which birth it is of is not known here.
[[nodiscard]] life::fact::SquadHere Squad(
    const life::Rules& rules, const life::Map& map, CSE_ALifeOnlineOfflineGroup& squad);

// The terrain a squad of people is written for, when its section names one once and for all, nothing asks for it and
// nothing protects it: that is the home of a garrison, and no order. Else none.
[[nodiscard]] life::Index Garrison(
    const life::Rules& rules, const life::Map& map, const CSE_ALifeOnlineOfflineGroup& squad);

// The rank of the people of a squad's section, of a hundred: what a level they are born on asks of others; none8 of
// beasts.
[[nodiscard]] u8 Hardness(const life::Rules& rules, shared_str squad_section);

// Of a terrain, out of its settings, which are read at the first question: how many squads it admits, its region by its
// own word before the rows, the squads its birth lines name, and whether its kinds are said and not to be added to.
[[nodiscard]] u8 Room(CSE_ALifeSmartZone& terrain);
[[nodiscard]] xr_string Region(CSE_ALifeSmartZone& terrain, pcstr level);
[[nodiscard]] const xr_vector<shared_str>& BornAt(CSE_ALifeSmartZone& terrain);
[[nodiscard]] bool SaysItsKinds(CSE_ALifeSmartZone& terrain);
// The communities, as squads name them, of all squads of beasts.
[[nodiscard]] const xr_vector<shared_str>& NamesOfBeasts(const life::Rules& rules);
} // namespace LifeEvidence
