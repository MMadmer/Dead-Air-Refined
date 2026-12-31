// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>
#include <cmath>

#include <emmintrin.h>

#include "xrCore/xrCore.h"

namespace xray::render
{
constexpr u32 kSkinLinks = 4;

// A vertex of a model in its bind pose, whatever the number of bones its file links a vertex to. da_skinning.hlsl reads
// the same bytes.
struct SkinVertex
{
    Fvector P;
    u32 frame[3]; // the normal, the tangent, the binormal (skin_pack_frame)
    Fvector2 tc;
    u16 bone[kSkinLinks];
    u16 weight[kSkinLinks]; // their sum is 65535; a link without a weight names the first bone
};
static_assert(sizeof(SkinVertex) == 48);

// A vertex as the model shaders take it: posed by the skinning pass, or the bind pose of a part that rides one bone.
struct SkinnedVertex
{
    Fvector P;
    u32 frame[3];
    Fvector2 tc;
};
static_assert(sizeof(SkinnedVertex) == 32);

// Ten bits an axis, z in the lowest: the order the model shaders unpack a direction in. The three keep their relative
// lengths: they are scaled together when an axis of one is past what the format holds.
inline void skin_pack_frame(const Fvector (&frame)[3], u32 (&out)[3])
{
    const __m128 directions[3] = {_mm_setr_ps(frame[0].z, frame[0].y, frame[0].x, 0.f),
        _mm_setr_ps(frame[1].z, frame[1].y, frame[1].x, 0.f), _mm_setr_ps(frame[2].z, frame[2].y, frame[2].x, 0.f)};
    const __m128 one = _mm_set1_ps(1.f), half = _mm_set1_ps(0.5f);
    __m128 largest = one;
    for (const __m128& d : directions)
        largest = _mm_max_ps(largest, _mm_andnot_ps(_mm_set1_ps(-0.f), d));
    largest = _mm_max_ps(largest, _mm_movehl_ps(largest, largest));
    largest = _mm_max_ss(largest, _mm_shuffle_ps(largest, largest, 1));
    largest = _mm_shuffle_ps(largest, largest, 0);
    for (u32 i = 0; i < 3; ++i)
    {
        const __m128 share = _mm_add_ps(_mm_mul_ps(_mm_div_ps(directions[i], largest), half), half);
        const __m128 level = _mm_mul_ps(_mm_max_ps(_mm_min_ps(share, one), _mm_setzero_ps()), _mm_set1_ps(1023.f));
        alignas(16) u32 axis[4];
        _mm_store_si128(reinterpret_cast<__m128i*>(axis), _mm_cvttps_epi32(_mm_add_ps(level, half)));
        out[i] = axis[0] | axis[1] << 10 | axis[2] << 20;
    }
}

inline Fvector skin_unpack_direction(const u32 packed)
{
    const auto axis = [&](const u32 at) { return float(packed >> at & 1023) * (2.f / 1023.f) - 1.f; };
    return {axis(20), axis(10), axis(0)};
}

// The first `links` weights as sixteen bits each, exactly one in sum: the last of them takes what the rounding left.
inline void skin_set_links(SkinVertex& v, const u16* bones, const float* weights, u32 links)
{
    u32 left = 65535;
    for (u32 i = 0; i < kSkinLinks; ++i)
    {
        v.bone[i] = bones[i < links ? i : 0];
        u32 weight = 0;
        if (i + 1 < links)
            weight = std::min(left, u32(std::clamp(weights[i], 0.f, 1.f) * 65535.f + 0.5f));
        else if (i + 1 == links)
            weight = left;
        v.weight[i] = u16(weight);
        left -= weight;
    }
}

inline float skin_weight(const SkinVertex& v, u32 link) { return float(v.weight[link]) / 65535.f; }

inline Fvector skin_normal(const SkinVertex& v)
{
    const auto axis = [&](const u32 shift) { return float(v.frame[0] >> shift & 1023) / 1023.f * 2 - 1; };
    return {axis(20), axis(10), axis(0)};
}

// The vertex in the pose of the bones: `bone(id)` is the matrix of a bone.
template <typename Bones>
Fvector skin_position(const SkinVertex& v, const Bones& bone)
{
    Fvector out{0.f, 0.f, 0.f};
    for (u32 i = 0; i < kSkinLinks; ++i)
    {
        if (!v.weight[i])
            continue;
        Fvector p;
        bone(v.bone[i]).transform_tiny(p, v.P);
        out.mad(p, skin_weight(v, i));
    }
    return out;
}
} // namespace xray::render
