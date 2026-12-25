// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/ClipSet.h"
#include "xrCore/Animation/KeyLanes.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"

#include <algorithm>

namespace
{
constexpr u32 lanes = 4;

// Four turns of one frame.
struct FourTurns
{
    s16 x[lanes], y[lanes], z[lanes], w[lanes];
};
struct FourPlaces
{
    s16 x[lanes], y[lanes], z[lanes];
};
struct FourScales
{
    float scale[3][lanes], base[3][lanes];
};

u32 fours(const size_t tracks) { return u32((tracks + lanes - 1) / lanes); }

// The lower and the upper four of eight keys.
__m128 low_lanes(const __m128i keys) { return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(keys, keys), 16)); }
__m128 high_lanes(const __m128i keys) { return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(keys, keys), 16)); }

TurnLanes read(const FourTurns& keys)
{
    const __m128 step = _mm_set1_ps(KEY_QuantI);
    const __m128i xy = _mm_loadu_si128(reinterpret_cast<const __m128i*>(keys.x));
    const __m128i zw = _mm_loadu_si128(reinterpret_cast<const __m128i*>(keys.z));
    return {_mm_mul_ps(low_lanes(xy), step), _mm_mul_ps(high_lanes(xy), step), _mm_mul_ps(low_lanes(zw), step),
        _mm_mul_ps(high_lanes(zw), step)};
}

PlaceLanes read(const FourPlaces& keys, const FourScales& scales)
{
    const __m128i xy = _mm_loadu_si128(reinterpret_cast<const __m128i*>(keys.x));
    const __m128i z = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(keys.z));
    const auto place = [&](const __m128 key, const int axis) {
        return _mm_add_ps(_mm_mul_ps(key, _mm_loadu_ps(scales.scale[axis])), _mm_loadu_ps(scales.base[axis]));
    };
    return {place(low_lanes(xy), 0), place(high_lanes(xy), 1), place(low_lanes(z), 2)};
}

Fvector place_of(const ClipSet::Track& track, const u32 frame)
{
    const Fvector& s = track.scale;
    const Fvector& b = track.base;
    if (track.places)
    {
        const CKeyQT16& k = track.places[frame];
        return {float(k.x1) * s.x + b.x, float(k.y1) * s.y + b.y, float(k.z1) * s.z + b.z};
    }
    if (track.small_places)
    {
        const CKeyQT8& k = track.small_places[frame];
        return {float(k.x1) * s.x + b.x, float(k.y1) * s.y + b.y, float(k.z1) * s.z + b.z};
    }
    return b;
}

bool turns(const ClipSet::Track& track, const u32 frames)
{
    return !track.one_turn &&
        std::any_of(track.turns, track.turns + frames, [&](const CKeyQR& key) { return key != track.turns[0]; });
}

bool moves(const ClipSet::Track& track, const u32 frames)
{
    if (!track.places && !track.small_places)
        return false;
    const Fvector first = place_of(track, 0);
    for (u32 frame = 1; frame < frames; ++frame)
    {
        const Fvector place = place_of(track, frame);
        if (place.x != first.x || place.y != first.y || place.z != first.z)
            return true;
    }
    return false;
}
} // namespace

// Where the parts of a clip are, from the clip's start: the scales of the tracks that move, the keys of those that stand
// still, the numbers of the tracks - of every four that turn, of every four that move, of the ones that do not -, then the
// frames.
struct ClipSet::Layout
{
    size_t still_places, still_turns, numbers, frames, stride, end;

    explicit Layout(const Clip& clip)
    {
        still_places = clip.places * sizeof(FourScales);
        still_turns = still_places + clip.still_places * sizeof(Fvector);
        numbers = still_turns + clip.still_turns * sizeof(CKeyQR);
        const size_t tracks = size_t(clip.turns + clip.places) * lanes + clip.still_turns + clip.still_places;
        frames = (numbers + tracks * sizeof(u16) + 15) & ~size_t(15);
        stride = clip.turns * sizeof(FourTurns) + clip.places * sizeof(FourPlaces);
        end = (frames + stride * clip.frames + 15) & ~size_t(15);
    }
};

void ClipSet::add(const u32 frames, const std::span<const Track> tracks, const u32 track_count)
{
    xr_vector<const Track*> turning, turned, moving, standing;
    for (const Track& track : tracks)
    {
        (turns(track, frames) ? turning : turned).push_back(&track);
        (moves(track, frames) ? moving : standing).push_back(&track);
    }
    Clip clip;
    clip.frames = frames;
    clip.start = u32(m_block.size());
    clip.turns = u16(fours(turning.size()));
    clip.places = u16(fours(moving.size()));
    clip.still_turns = u16(turned.size());
    clip.still_places = u16(standing.size());
    clip.whole = tracks.size() == track_count;
    // The last four are filled up with the last track.
    for (auto* const list : {&turning, &moving})
    {
        while (list->size() % lanes)
            list->push_back(list->back());
    }

    const Layout layout(clip);
    m_block.resize(m_block.size() + layout.end);
    u8* const data = m_block.data() + clip.start;

    auto* const scales = reinterpret_cast<FourScales*>(data);
    for (size_t i = 0; i < moving.size(); ++i)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            scales[i / lanes].scale[axis][i % lanes] = moving[i]->scale[axis];
            scales[i / lanes].base[axis][i % lanes] = moving[i]->base[axis];
        }
    }
    auto* place = reinterpret_cast<Fvector*>(data + layout.still_places);
    for (const Track* track : standing)
        *place++ = place_of(*track, 0);
    auto* turn = reinterpret_cast<CKeyQR*>(data + layout.still_turns);
    for (const Track* track : turned)
        *turn++ = track->turns[0];
    auto* number = reinterpret_cast<u16*>(data + layout.numbers);
    for (const auto* const list : {&turning, &moving, &turned, &standing})
    {
        for (const Track* track : *list)
            *number++ = track->number;
    }

    for (size_t i = 0; i < turning.size(); i += lanes)
    {
        const CKeyQR* const keys[lanes]{turning[i]->turns, turning[i + 1]->turns, turning[i + 2]->turns, turning[i + 3]->turns};
        const auto key = [&](const u32 lane, const u32 frame) {
            return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(keys[lane] + frame));
        };
        u8* row = data + layout.frames + i / lanes * sizeof(FourTurns);
        for (u32 frame = 0; frame < frames; ++frame, row += layout.stride)
        {
            const __m128i first = _mm_unpacklo_epi16(key(0, frame), key(1, frame));
            const __m128i last = _mm_unpacklo_epi16(key(2, frame), key(3, frame));
            auto& four = *reinterpret_cast<FourTurns*>(row);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(four.x), _mm_unpacklo_epi32(first, last));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(four.z), _mm_unpackhi_epi32(first, last));
        }
    }
    for (size_t i = 0; i < moving.size(); ++i)
    {
        const Track& track = *moving[i];
        u8* row = data + layout.frames + clip.turns * sizeof(FourTurns) + i / lanes * sizeof(FourPlaces);
        for (u32 frame = 0; frame < frames; ++frame, row += layout.stride)
        {
            const CKeyQT16 key = track.places ? track.places[frame] :
                CKeyQT16{track.small_places[frame].x1, track.small_places[frame].y1, track.small_places[frame].z1};
            auto& four = *reinterpret_cast<FourPlaces*>(row);
            four.x[i % lanes] = key.x1;
            four.y[i % lanes] = key.y1;
            four.z[i % lanes] = key.z1;
        }
    }
    m_clips.push_back(clip);
}

void ClipSet::finish()
{
    m_block.shrink_to_fit();
    m_clips.shrink_to_fit();
}

ClipSet::Moment ClipSet::at(const u32 clip, const float seconds) const
{
    const u32 frames = m_clips[clip].frames;
    const float time = _max(seconds * SAMPLE_FPS, 0.f);
    const u32 passed = u32(time);
    // A motion turns over by itself, so past the end is only the moment it does.
    const u32 frame = passed < frames ? passed : passed % frames;
    return {frame, frame + 1 == frames ? 0 : frame + 1, clampr(time - float(passed), 0.f, 1.f)};
}

void ClipSet::sample(const u32 number, const Moment& moment, const u16* bones, const u8* wanted, BoneKey* keys) const
{
    const Clip& clip = m_clips[number];
    const Layout layout(clip);
    const u8* const data = m_block.data() + clip.start;
    const u8* const now = data + layout.frames + moment.frame * layout.stride;
    const u8* const next = data + layout.frames + moment.next * layout.stride;
    const Between between(moment.share);

    const u16* tracks = reinterpret_cast<const u16*>(data + layout.numbers);
    const auto four = [&](u16 (&of)[lanes]) {
        for (u32 i = 0; i < lanes; ++i)
            of[i] = bones[tracks[i]];
        tracks += lanes;
        return wanted[of[0]] | wanted[of[1]] | wanted[of[2]] | wanted[of[3]];
    };

    u16 bone[lanes];
    const auto* turns_now = reinterpret_cast<const FourTurns*>(now);
    const auto* turns_next = reinterpret_cast<const FourTurns*>(next);
    for (u32 i = 0; i < clip.turns; ++i)
    {
        if (!four(bone))
            continue;
        TurnLanes turn = between(read(turns_now[i]), read(turns_next[i]));
        _MM_TRANSPOSE4_PS(turn.x, turn.y, turn.z, turn.w);
        _mm_store_ps(&keys[bone[0]].Q.x, turn.x);
        _mm_store_ps(&keys[bone[1]].Q.x, turn.y);
        _mm_store_ps(&keys[bone[2]].Q.x, turn.z);
        _mm_store_ps(&keys[bone[3]].Q.x, turn.w);
    }

    const auto* scales = reinterpret_cast<const FourScales*>(data);
    const auto* places_now = reinterpret_cast<const FourPlaces*>(turns_now + clip.turns);
    const auto* places_next = reinterpret_cast<const FourPlaces*>(turns_next + clip.turns);
    for (u32 i = 0; i < clip.places; ++i)
    {
        if (!four(bone))
            continue;
        PlaceLanes place = between(read(places_now[i], scales[i]), read(places_next[i], scales[i]));
        __m128 unused = _mm_setzero_ps();
        _MM_TRANSPOSE4_PS(place.x, place.y, place.z, unused);
        _mm_store_ps(&keys[bone[0]].T.x, place.x);
        _mm_store_ps(&keys[bone[1]].T.x, place.y);
        _mm_store_ps(&keys[bone[2]].T.x, place.z);
        _mm_store_ps(&keys[bone[3]].T.x, unused);
    }

    const auto* turn = reinterpret_cast<const CKeyQR*>(data + layout.still_turns);
    for (u32 i = 0; i < clip.still_turns; ++i)
    {
        const __m128i key = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(turn + i));
        _mm_store_ps(&keys[bones[*tracks++]].Q.x, _mm_mul_ps(low_lanes(key), _mm_set1_ps(KEY_QuantI)));
    }
    const auto* place = reinterpret_cast<const Fvector*>(data + layout.still_places);
    for (u32 i = 0; i < clip.still_places; ++i)
        keys[bones[*tracks++]].T = place[i];
}
