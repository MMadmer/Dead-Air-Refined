// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rows of dead_air_x64_life.ltx and of what modules laid over it, read into the tables of the life. A key that is
// no good is said with its section, and the default stands.
#pragma once

#include "xrLife/Rules.h"

#include <memory>

class CInifile;

namespace LifeRules
{
// `communities` are the game's, in the order of its own index of them (CHARACTER_COMMUNITY), and stay in it.
[[nodiscard]] std::shared_ptr<const life::Rules> Read(const CInifile& settings, std::span<const xr_string> communities,
    xr_vector<xr_string>& faults);
// The same of the game that runs; what is wrong goes to the log.
[[nodiscard]] std::shared_ptr<const life::Rules> Read();

// ---- the names in the rows, for whoever turns sections, terrains and levels of the game into numbers ----------------
// (LifeEvidence, LifeMap.) They go through the rows at each call: the answer is remembered by the one who asks.

// The family of a creature's section, or of a squad's by its strongest member: of the row whose `sections` name it or
// what it inherits, else by `classes`, then `species`, else of the row nearest in `mass`; none8 for what is no beast.
[[nodiscard]] u8 FamilyOf(const life::Rules& rules, const CInifile& settings, pcstr section);
// The community a squad's section brings; none8 for beasts and for what has none.
[[nodiscard]] u8 CommunityOf(const life::Rules& rules, const CInifile& settings, pcstr squad);
// The kind of a squad's section: of the row whose `squads` name it or what it inherits, else of the first whose
// `factions` and `people` hold it; none8 for beasts and for what no row holds.
[[nodiscard]] u8 SquadKindOf(const life::Rules& rules, const CInifile& settings, pcstr squad);
// The calling of somebody: `people` of [life_calling_*] names his section, or `marks` the mark his job puts on the map
// (level_spot); none8 when nothing is said. Either name may be null.
[[nodiscard]] u8 CallingOf(const life::Rules& rules, const CInifile& settings, pcstr section, pcstr mark);
// Whose people enter and leave the Zone at a terrain (`sources` of [life_faction_*]); 0 nobody's.
[[nodiscard]] life::Communities SourceAt(const life::Rules& rules, const CInifile& settings, pcstr terrain);
// The region of a terrain: the name of the row [life_region_*] that names it or its level, else the level itself.
[[nodiscard]] xr_string RegionOf(const CInifile& settings, pcstr terrain, pcstr level);
// [life] neutral, never_falls: nobody attacks anybody there; no campaign has it for a stake.
[[nodiscard]] bool IsNeutral(const CInifile& settings, pcstr terrain);
[[nodiscard]] bool NeverFalls(const CInifile& settings, pcstr terrain);
// [life] radio_things: whoever has one of them writes over the air and hears it.
[[nodiscard]] bool IsRadio(const CInifile& settings, pcstr item);
} // namespace LifeRules
