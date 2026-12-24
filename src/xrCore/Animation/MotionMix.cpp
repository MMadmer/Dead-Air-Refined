// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/KeyLanes.h"
#include "xrCore/Animation/MotionMix.h"

#include <algorithm>
#include <functional>

namespace poses
{
namespace
{
constexpr u32 lanes = 4;

// The bones that are mixed, four by four: the last ones are filled up with the last bone.
struct Mixed
{
    u16 bones[BoneSet::capacity];
    u32 fours{};
    u8 wanted[ClipSet::key_count]{};

    explicit Mixed(const BoneSet& set)
    {
        u32 count = 0;
        set.for_each([&](const u16 bone) {
            bones[count++] = bone;
            wanted[bone] = 1;
        });
        for (; count % lanes; ++count)
            bones[count] = bones[count - 1];
        fours = count / lanes;
    }
};

using Pose = KeyLanes[BoneSet::capacity / lanes];

KeyLanes load(const BoneKey& a, const BoneKey& b, const BoneKey& c, const BoneKey& d)
{
    KeyLanes key;
    TurnLanes& turn = key.turn;
    turn = {_mm_load_ps(&a.Q.x), _mm_load_ps(&b.Q.x), _mm_load_ps(&c.Q.x), _mm_load_ps(&d.Q.x)};
    _MM_TRANSPOSE4_PS(turn.x, turn.y, turn.z, turn.w);
    PlaceLanes& place = key.place;
    place = {_mm_load_ps(&a.T.x), _mm_load_ps(&b.T.x), _mm_load_ps(&c.T.x)};
    __m128 last = _mm_load_ps(&d.T.x);
    _MM_TRANSPOSE4_PS(place.x, place.y, place.z, last);
    return key;
}

KeyLanes load(const BoneKey* keys, const u16* bones)
{
    return load(keys[bones[0]], keys[bones[1]], keys[bones[2]], keys[bones[3]]);
}

void store(KeyLanes key, BoneKey (&to)[lanes])
{
    TurnLanes& turn = key.turn;
    _MM_TRANSPOSE4_PS(turn.x, turn.y, turn.z, turn.w);
    PlaceLanes& place = key.place;
    __m128 last = _mm_setzero_ps();
    _MM_TRANSPOSE4_PS(place.x, place.y, place.z, last);
    const __m128 turns[lanes]{turn.x, turn.y, turn.z, turn.w}, places[lanes]{place.x, place.y, place.z, last};
    for (u32 i = 0; i < lanes; ++i)
    {
        _mm_store_ps(&to[i].Q.x, turns[i]);
        _mm_store_ps(&to[i].T.x, places[i]);
    }
}

void sample(const MotionMix& mix, const PlayedMotion& motion, const ClipSet::Moment& moment, const Mixed& mixed, BoneKey* keys)
{
    if (!motion.whole || !motion.clips->whole(motion.clip))
    {
        for (u32 i = 0; i < mixed.fours * lanes; ++i)
            keys[mixed.bones[i]] = mix.bound[mixed.bones[i]];
    }
    motion.clips->sample(motion.clip, moment, motion.bones, mixed.wanted, keys);
}

void sample(const MotionMix& mix, const PlayedMotion& motion, const BoneSet& bones, const Mixed& mixed, BoneKey* keys)
{
    sample(mix, motion, motion.clips->at(motion.clip, motion.seconds), mixed, keys);
    if (channel_adds(motion.channel))
    {
        BoneKey first[ClipSet::key_count];
        sample(mix, motion, ClipSet::Moment{}, mixed, first);
        bones.for_each([&](const u16 bone) {
            BoneKey& key = keys[bone];
            const Fquaternion turn = key.Q;
            key.Q.mul(turn, Fquaternion().inverse(first[bone].Q));
            key.T.sub(first[bone].T);
        });
    }
    for (const Layer& layer : mix.layers)
    {
        if (layer.kind == LayerKind::MotionTurn && motion.blend && layer.motion == motion.blend && bones.test(layer.bone))
            keys[layer.bone].Q.set(layer.value);
    }
}

// False when nothing plays on the channel.
bool mix_channel(const MotionMix& mix, const u32 channel, const BoneSet& bones, const Mixed& mixed, Pose& pose)
{
    const PlayedMotion* playing[MAX_BLENDED];
    u32 count = 0;
    for (const PlayedMotion& motion : mix.motions)
    {
        if (motion.channel == channel)
            playing[count++] = &motion;
    }
    if (count > 2)
        std::sort(playing, playing + count, [](const auto* a, const auto* b) { return a->weight > b->weight; });

    const bool carried = channel == 0 && mix.carried.from;
    float total = 0.f;
    if (carried)
    {
        total = mix.carried.weight;
        const Between between(mix.carried.way);
        for (u32 four = 0; four < mixed.fours; ++four)
        {
            const u16* const of = mixed.bones + four * lanes;
            pose[four] = between(load(mix.carried.from, of), load(mix.carried.rest, of));
        }
    }
    for (u32 i = 0; i < count; ++i)
    {
        BoneKey keys[ClipSet::key_count];
        sample(mix, *playing[i], bones, mixed, keys);
        total += playing[i]->weight;
        const bool over = carried || i;
        const Between between(over && !fis_zero(total) ? clampr(playing[i]->weight / total, 0.f, 1.f) : 0.f);
        for (u32 four = 0; four < mixed.fours; ++four)
        {
            const KeyLanes key = load(keys, mixed.bones + four * lanes);
            pose[four] = over ? between(pose[four], key) : key;
        }
    }
    return carried || count;
}

// The change by a share of its angle and its way.
void add(KeyLanes& pose, const KeyLanes& change, const float share)
{
    BoneKey to[lanes], by[lanes];
    store(pose, to);
    store(change, by);
    for (u32 i = 0; i < lanes; ++i)
    {
        Fvector axis;
        float angle;
        by[i].Q.get_axis_angle(axis, angle);
        const Fquaternion turn = to[i].Q;
        to[i].Q.mul(Fquaternion().rotation(axis, angle * share), turn);
        to[i].T.mad(by[i].T, share);
    }
    pose = load(to[0], to[1], to[2], to[3]);
}

void write(const KeyLanes& key, const u16* bones, Fmatrix* places)
{
    const auto& [x, y, z, w] = key.turn;
    const __m128 one = _mm_set1_ps(1.f), two = _mm_set1_ps(2.f), zero = _mm_setzero_ps();
    const __m128 xx = _mm_mul_ps(x, x), yy = _mm_mul_ps(y, y), zz = _mm_mul_ps(z, z);
    const __m128 xy = _mm_mul_ps(x, y), xz = _mm_mul_ps(x, z), yz = _mm_mul_ps(y, z);
    const __m128 wx = _mm_mul_ps(w, x), wy = _mm_mul_ps(w, y), wz = _mm_mul_ps(w, z);
    const auto on_axis = [&](const __m128 a, const __m128 b) { return _mm_sub_ps(one, _mm_mul_ps(two, _mm_add_ps(a, b))); };
    const auto sum = [&](const __m128 a, const __m128 b) { return _mm_mul_ps(two, _mm_add_ps(a, b)); };
    const auto difference = [&](const __m128 a, const __m128 b) { return _mm_mul_ps(two, _mm_sub_ps(a, b)); };
    __m128 rows[4][lanes]{
        {on_axis(yy, zz), difference(xy, wz), sum(xz, wy), zero},
        {sum(xy, wz), on_axis(xx, zz), difference(yz, wx), zero},
        {difference(xz, wy), sum(yz, wx), on_axis(xx, yy), zero},
        {key.place.x, key.place.y, key.place.z, one},
    };
    for (u32 row = 0; row < 4; ++row)
    {
        _MM_TRANSPOSE4_PS(rows[row][0], rows[row][1], rows[row][2], rows[row][3]);
        for (u32 i = 0; i < lanes; ++i)
            _mm_storeu_ps(places[bones[i]].m[row], rows[row][i]);
    }
}
} // namespace

void mix(const MotionMix& mix, const BoneSet& bones, Fmatrix* places)
{
    const Mixed mixed(bones);
    Pose pose, over;
    if (!mix_channel(mix, 0, bones, mixed, pose))
        std::fill_n(pose, mixed.fours, KeyLanes{});
    float taken = 0.f;
    for (u32 channel = 1; channel < MAX_CHANNELS; ++channel)
    {
        if (!mix_channel(mix, channel, bones, mixed, over))
            continue;
        const float share = mix.channel_shares[channel];
        if (channel_adds(channel))
        {
            for (u32 four = 0; four < mixed.fours; ++four)
                add(pose[four], over[four], share);
            continue;
        }
        taken += share;
        const Between between(taken > 0.f ? share / taken : 0.f);
        for (u32 four = 0; four < mixed.fours; ++four)
            pose[four] = between(pose[four], over[four]);
    }
    for (u32 four = 0; four < mixed.fours; ++four)
        write(pose[four], mixed.bones + four * lanes, places);
}

void mix_first(const MotionMix& mix, const BoneSet& bones, BoneKey* keys)
{
    const Mixed mixed(bones);
    Pose pose;
    if (!mix_channel(mix, 0, bones, mixed, pose))
        return;
    for (u32 four = 0; four < mixed.fours; ++four)
    {
        BoneKey of_four[lanes];
        store(pose[four], of_four);
        for (u32 i = 0; i < lanes; ++i)
            keys[mixed.bones[four * lanes + i]] = of_four[i];
    }
}
} // namespace poses
