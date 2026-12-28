// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The names of the mechanism, as data, scripts and saves have them, in the order of their enumerations.
#pragma once

#include "Map.h"
#include "Rules.h"
#include "State.h"

#include <string_view>

namespace life::names
{
constexpr pcstr entries[]{"none", "killed", "lost", "wounded", "saved", "fought", "fled", "robbed", "paid_toll",
    "came_in", "left", "joined", "turned", "place_taken", "place_lost", "place_given", "place_settled", "nest_cleared",
    "nest_settled", "hunted", "found", "delivered", "caravan_lost", "ordered", "campaign_began", "campaign_over",
    "truce_made", "emission", "storm", "missing", "found_dead", "succeeded", "dream_reached", "rose", "evening",
    "helped", "threat", "told", "answered", "unanswered", "cheated", "dealt", "studied"};
static_assert(std::size(entries) == size_t(EntryKind::Count));

constexpr pcstr offers[]{"goods", "nest", "missing", "killer", "escort", "captive"};
static_assert(std::size(offers) == size_t(OfferKind::Captive) + 1);

constexpr pcstr goods[]{"meals", "dressings", "rounds", "arms", "kit", "artefacts"};
static_assert(std::size(goods) == Limits::goods && Goods::Artefacts == 5);

constexpr pcstr loads[]{"valuables", "dressings", "meals", "rounds"};
static_assert(std::size(loads) == size_t(Load::Rounds) + 1);

constexpr pcstr parts[]{"did", "suffered", "saw", "heard", "told"};
static_assert(std::size(parts) == size_t(Part::Told) + 1);

constexpr pcstr traits[]{"courage", "greed", "loyalty", "company", "diligence"};
static_assert(std::size(traits) == Limits::traits && size_t(Trait::Diligence) + 1 == Limits::traits);

constexpr pcstr needs[]{"rest", "food", "supplies", "pay"};
static_assert(std::size(needs) == Limits::needs && size_t(Need::Pay) + 1 == Limits::needs);

constexpr pcstr steps[]{"novice", "experienced", "veteran", "master"};
static_assert(std::size(steps) == Limits::steps);

constexpr pcstr ties[]{"friend", "debtor", "saviour", "foe", "leader"};
static_assert(std::size(ties) == size_t(TieKind::Leader) + 1);

constexpr pcstr tallies[]{"people", "beasts", "artefacts", "outings", "wounds", "saved", "places"};
static_assert(std::size(tallies) == size_t(Tally::Places) + 1);

constexpr pcstr places[]{
    "base", "camp", "outpost", "shelter", "field", "lair", "source", "neutral", "underground"}; // bits of Kinds

constexpr pcstr calls[]{
    "none", "wounded", "goods", "sale", "nest", "missing", "escort", "comrades", "attacked", "visit"};
static_assert(std::size(calls) == size_t(CallKind::Count));

constexpr pcstr motives[]{"none", "pay", "friend", "kindness", "duty"};
static_assert(std::size(motives) == size_t(Motive::Duty) + 1);
constexpr pcstr causes[]{"unknown", "person", "beast", "hazard", "field", "wound", "script", "player"};
static_assert(std::size(causes) == size_t(Cause::Player) + 1);

constexpr pcstr moves[]{"trade", "search", "hunt", "waylay", "avoid", "join", "pursue", "guard", "home"};
static_assert(std::size(moves) == size_t(Move::Count));

constexpr pcstr turns[]{"coming", "met", "cheated", "nobody", "late", "stranger", "dead", "silence"}; // from Coming on
static_assert(std::size(turns) == Turns::Silence - Turns::Coming + 1);

// The index of a name; none8 for one that is not among them.
template <size_t Count>
constexpr u8 find(const pcstr (&all)[Count], const std::string_view name)
{
    for (size_t i = 0; i < Count; ++i)
        if (name == all[i])
            return u8(i);
    return none8;
}
} // namespace life::names
