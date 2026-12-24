// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFile.h"
#include "SoundLevels.h"

#include <span>

// What is found in the samples of a recording, once and for good.
struct SoundFindings
{
    float loudness{ -120.f }; // LUFS it usually has where it is loud
    float peak{};             // the highest point of its wave
    float ends{};             // the higher of its first and its last sample: the step it begins or ends with
    SoundCut cut;             // what is no part of it at its ends,
    SoundCut asked;           // and what of that a table has asked for

    // Of a recording that is there whole: its samples, without what is cut of them, and what the meter makes of them.
    [[nodiscard]] static SoundFindings of(
        std::span<const float> samples, u32 rate, u32 channels, std::span<const SoundLevel> levels);
    // Of one in its file, with all that is wrong at its ends: a long one is looked at here and there.
    [[nodiscard]] static SoundFindings of(SoundFile& file, const SoundCut& asked);
};

// Samples far over the full scale at the very ends of a recording, beside a wave that is nothing like them: what an
// editor has left there.
[[nodiscard]] SoundCut broken_ends(SoundFile& file);

// A recording that begins or ends with a step in its wave clicks. The step, a value for each channel, is let go over so
// many frames: all of it is taken from the frame at the very end, and less from each one farther from it.
namespace SoundEdge
{
inline constexpr u32 FRAMES = 96;

void take_from_start(std::span<float> samples, u32 channels, const float* step);
void take_from_end(std::span<float> samples, u32 channels, const float* step);
} // namespace SoundEdge
