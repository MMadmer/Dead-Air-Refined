// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "alife_space.h"

#include <array>

// What the game's configs say of relations: where a friend begins, and what it costs to do something to somebody.
struct RelationRules
{
    explicit RelationRules(const CInifile& ini);

    struct Change
    {
        int goodwill{}; // of those around whoever it was done to
        int reputation{}; // of whoever did it
    };

    struct Deed
    {
        std::array<Change, 3> by_relation; // how whoever it was done to felt before: a friend, neutral, an enemy
        int community{}; // the goodwill of his community, were it to feel with him wholly
    };

    Deed kill, help;
    Deed attack;
    Deed attack_in_danger; // by an enemy of the enemy he is fighting

    struct Limits
    {
        int low{}, high{};
        int apply(int value) const { return std::clamp(value, low, high); }
    };
    Limits person, community;

    // The attitudes at which one is no longer an enemy, and is a friend.
    int neutral_from{}, friend_from{};
    // The goodwill that makes a person a friend, neutral, an enemy.
    std::array<int, 3> goodwill{};

    u32 attack_pause{}; // ms between two attacks of the player that count
    u32 fight_memory{}; // ms a fight is remembered after the last hit
};

const RelationRules& relation_rules();
void read_relation_rules();
