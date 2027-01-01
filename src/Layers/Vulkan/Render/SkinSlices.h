// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

class CInifile;

namespace xray::render
{
// configs\engine\torn_limb.ltx: what the cuts of all limbs are drawn with.
struct TornLimb
{
    shared_str flesh, left_thigh;
    u32 slices_across, slices_down;
    float plain_bone;

    void Read(const Tuning::Section& in)
    {
        in(flesh, "flesh");
        in(slices_across, "slices_across", 1, 16);
        in(slices_down, "slices_down", 1, 16);
        in(plain_bone, "plain_bone", 0.f);
        in(left_thigh, "left_thigh");
    }
};
inline const Tuning::Table<TornLimb> g_torn_limb{"engine_torn_limb"};

// What the cut of a limb shows: a picture of the inside of it, and the bones that stand out of the meat there.
struct SkinSlice
{
    // In the radii of the cut: x to the outer side of the limb, y to what is at the top of the picture.
    struct Bone
    {
        float x, y, wide, high;
    };

    Fvector2 corner{0.f, 0.f}, size{1.f, 1.f}; // of the picture in the texture
    bool palm{}; // the side of the palm is at the top of it, not the front of the body
    xr_vector<Bone> bones;

    // Of a limb that has none of its own: the whole texture, a bone in the middle of it.
    static SkinSlice plain();
};

// [gore_slices] of the game's configuration.
class SkinSlices
{
public:
    void load(const CInifile& settings);
    // By a part of the name of the bone that has come off.
    const SkinSlice& of(pcstr bone) const;

private:
    xr_vector<std::pair<shared_str, SkinSlice>> m_known;
    SkinSlice m_any;
};
} // namespace xray::render
