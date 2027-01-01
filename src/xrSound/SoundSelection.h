// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundMixTable.h"

// Which of the sounds that play get a voice.
namespace SoundSelection
{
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
