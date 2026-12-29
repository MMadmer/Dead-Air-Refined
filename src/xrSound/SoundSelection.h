// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundMixTable.h"

// Which of the sounds that play get a voice.
namespace SoundSelection
{
// A sound that has a voice is worth this much more than one that has none: two that are about as important do not take
// it from each other over and over.
constexpr float VOICED = 1.41f;

struct Claim
{
    float importance{};
    u32 number{};  // of the sound's start: of two alike the older one goes first
    u8 limit{ SoundMixTable::NONE }; // that it shares with others
    bool voiced{};
    bool kept{};   // whatever comes: it has only just got its voice
    void* owner{};
};

// Puts those that get one of the `voices` first and returns how many they are.
[[nodiscard]] size_t choose(xr_vector<Claim>& claims, size_t voices, const xr_vector<SoundLimit>& limits);
} // namespace SoundSelection
