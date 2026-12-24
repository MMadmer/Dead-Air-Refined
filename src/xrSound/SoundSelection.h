// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"

// Which of the sounds that play get a voice.
namespace SoundSelection
{
// A sound that has a voice is worth this much more than one that has none: two that are about as important do not take
// it from each other over and over.
constexpr float VOICED = 1.41f;

// Only so many sounds of a kind are worth hearing at once, whatever room there is.
enum class Kind : u8
{
    Any,
    Debris, // what falls and rolls: casings, stones, dropped things
    Step,
    Count
};
constexpr u32 MOST[u32(Kind::Count)]{ u32(-1), 12, 16 };

[[nodiscard]] Kind kind_of(u32 game_type);

struct Claim
{
    float importance{};
    u32 number{};  // of the sound's start: of two alike the older one goes first
    Kind kind{};
    bool voiced{};
    bool kept{};   // whatever comes: it has only just got its voice
    void* owner{};
};

// Puts those that get one of the `voices` first and returns how many they are.
[[nodiscard]] size_t choose(xr_vector<Claim>& claims, size_t voices);
} // namespace SoundSelection
