// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which of the far ones are really seen. What the camera does not look at or the hills of the picture hide costs a box; the
// rest is asked by rays, some a frame, whose answers come with the next one. Whoever was seen stays so for a moment, and whoever
// comes into the picture unknown is taken for seen, so that nobody appears out of nothing.
#pragma once

#include "xrCore/Tuning.h"

#include <array>
#include <span>

namespace crowd::far_life
{
// configs\engine\far_squads.ltx
struct FarSight
{
    float grace, forgotten;                   // seconds
    float above, above_by_distance, short_of; // metres

    void Read(const Tuning::Section& in)
    {
        in(grace, "grace");
        in(forgotten, "forgotten");
        in(above, "above");
        in(above_by_distance, "above_by_distance");
        in(short_of, "short_of");
    }
};
inline const Tuning::Table<FarSight> g_far_sight{"engine_far_squads_sight"};

struct Verdict
{
    float seen_until = -1;
    float asked_at = -1e6f; // the last time a ray was sent for it
    bool is_in_view = false; // as far as the camera and the hills of the picture go

    bool shows(const float now) const { return is_in_view && now < seen_until; }
    // It is in view this frame, or it is not.
    void look(bool in_view, float now);
};

class Rays
{
public:
    static constexpr u32 most = 16; // a frame

    struct Ray
    {
        u32 target; // who asked
        Fvector to;
        float range; // up to the thing itself
        bool is_free = false;
    };

    // Somebody in view asks for one. Those who wait the longest get theirs.
    void ask(u32 target, const Verdict& verdict, const Fvector& to);
    // The rays of this frame. What is asked for from here on is for the next one.
    std::span<Ray> choose(const Fvector& eye);

private:
    struct Asked
    {
        float since;
        u32 target;
        Fvector to;
    };
    std::array<Asked, most> m_asked{};
    std::array<Ray, most> m_rays{};
    u32 m_count = 0;
};
} // namespace crowd::far_life
