// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>
#include <cmath>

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
    float largest = 1.f;
    for (const Fvector& d : frame)
        largest = std::max({largest, std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)});
    const auto axis = [&](float v) { return u32(std::clamp(v / largest * 0.5f + 0.5f, 0.f, 1.f) * 1023.f + 0.5f); };
    for (u32 i = 0; i < 3; ++i)
        out[i] = axis(frame[i].z) | axis(frame[i].y) << 10 | axis(frame[i].x) << 20;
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
