// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Somebody as windows show him: in the talk, the trade, the search, the lists of the PDA, a message. The game's side
// makes it (xrGame/interface/sources/ItemsSource.cpp); a window shows what it is given.
#pragma once

#include "xrInterface/Model/ViewModel.h"

#include <optional>

namespace ui
{
enum class Attitude : u8
{
    None, // there is nothing to say of it: the player himself, a dead one
    Friend,
    Neutral,
    Enemy,
    Worst
};

struct PersonView
{
    static constexpr u16 Nobody = 0xFFFF;

    u16 id{Nobody};
    shared_str name, bio;
    shared_str role; // what he is to the player, as the map says it: a trader, a technician... None of most.
    shared_str portrait; // a texture of the descriptions
    // The words and the signs' textures. No sign: the faction hides it.
    shared_str faction, faction_words, faction_sign, faction_sign_wide;
    shared_str rank, rank_words, rank_sign;
    shared_str reputation_words, attitude_words;
    u32 reputation_color{0xFFFFFFFF};
    int rank_points{}, reputation_points{}, goodwill{};
    Attitude attitude{Attitude::None};
    bool dead{}, player{};

    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const PersonView&) const = default;
};

// Of anybody in the game by his number, there or far away. None: there is no such one.
Query<std::optional<PersonView>, u16>& person();

// The two factions of the war as the player's own sees them.
struct WarView
{
    shared_str ours, theirs;
    bool operator==(const WarView&) const = default;
};
// None: the player's faction is at no war.
Query<std::optional<WarView>>& war();
} // namespace ui
