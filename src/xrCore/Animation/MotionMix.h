// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Include/xrRender/KinematicAnimatedDefs.h"
#include "xrCore/Animation/CarriedPose.h"
#include "xrCore/Animation/ClipSet.h"
#include "xrCore/Animation/PoseLayers.h"

#include <span>

// How the motions that play on some bones at once become one place for each of them. The motions of a channel are mixed by
// their weights, the heaviest first, every next one by its share of the weight there is so far. Then the channels come
// over the first one in their order: the second takes the place of what is under it, the last two add to it what they
// changed since their own first frame.
namespace poses
{
constexpr bool channel_adds(const u32 channel) { return channel >= 2; }

// Where a motion that is played in place would have brought the model by now: over the ground from where the model stood at
// the first key, and its heading, as CObject has them. Height and lean are the motion's still.
struct GroundWay
{
    u16 bone{u16(-1)}; // the one all that the motion moves hangs on, none: nothing is taken out
    Fvector place{};
    float heading{};
};

struct PlayedMotion
{
    BlendRef blend; // the one that plays it, for the layers that turn a motion
    const ClipSet* clips{};
    const u16* bones{}; // of every track of the file, as ClipSet::sample takes them
    u16 clip{};
    u8 channel{};
    bool whole{}; // the file has a track for every bone of the model
    bool takes_over{}; // it is the one the carried pose gives way to
    float seconds{};
    float weight{};
    GroundWay taken_out;
};

struct MotionMix
{
    std::span<const PlayedMotion> motions; // of one channel MAX_BLENDED at most
    std::span<const float, MAX_CHANNELS> channel_shares;
    const BoneKey* bound{}; // every bone as the model is bound: where a motion does not tell it
    std::span<const Layer> layers; // those that turn a motion count
    CarriedPose carried; // among the motions of the first channel, before any of them
};

// The places about their parents of bones that take part in the same motions. Without a motion a bone stands on its parent.
void mix(const MotionMix& mix, const BoneSet& bones, Fmatrix* places);

// What the first channel alone makes of the bones. The keys stay as they are when nothing plays on it.
void mix_first(const MotionMix& mix, const BoneSet& bones, BoneKey* keys);
} // namespace poses
