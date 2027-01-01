// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the frames' depth tells of one lamp (LampVisibility.h): the place its volume takes on the screen, and what becomes
// of the answers, which come some frames after they were asked for.
#pragma once

#include "xrCore/_sphere.h"
#include "xrCore/_vector2.h"
#include "xrCore/_matrix.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
// Everything a lamp lights lies in the ball and, for a spot or a face of a point lamp, in the pyramid of its apex and the
// corners of its far side too.
struct LampVolume
{
    Fsphere ball;
    Fvector corners[5];
    bool pyramid{};
};

struct LampOutline
{
    u32 x0, y0, x1, y1; // the first pixel of its rectangle and the last one
    float nearest; // the view depth the volume begins at
};

// The volume, grown by `grow` metres, on a screen of width x height. False where it reaches past an edge of the screen or
// before the near plane: no depth of the frame speaks for all of it.
inline bool lamp_outline(const LampVolume& volume, const Fmatrix& view, const Fmatrix& project, u32 width, u32 height,
    float grow, LampOutline& out)
{
    const float near_plane = -project.c.z / project.k.z;
    // The slopes x / z and y / z it lies between.
    Fvector2 low{ -flt_max, -flt_max }, high{ flt_max, flt_max };
    out.nearest = 0.f;

    Fvector c;
    view.transform_tiny(c, volume.ball.P);
    const float radius = volume.ball.R + grow;
    if (c.z - radius > near_plane)
    {
        // The tangents from the eye.
        const float depth = c.z * c.z - radius * radius;
        const float wide = radius * _sqrt(c.x * c.x + depth), tall = radius * _sqrt(c.y * c.y + depth);
        low.set((c.x * c.z - wide) / depth, (c.y * c.z - tall) / depth);
        high.set((c.x * c.z + wide) / depth, (c.y * c.z + tall) / depth);
        out.nearest = c.z - radius;
    }
    if (volume.pyramid)
    {
        Fvector2 from{ flt_max, flt_max }, to{ -flt_max, -flt_max };
        float first = flt_max;
        for (const Fvector& corner : volume.corners)
        {
            Fvector p;
            view.transform_tiny(p, corner);
            first = std::min(first, p.z - grow);
            if (first <= near_plane)
                break;
            from.set(std::min(from.x, p.x / p.z), std::min(from.y, p.y / p.z));
            to.set(std::max(to.x, p.x / p.z), std::max(to.y, p.y / p.z));
        }
        if (first > near_plane)
        {
            // A point moved by `grow` moves its slope s by grow * sqrt(1 + s^2) / z at most.
            const auto spread = [&](float a, float b) {
                const float steepest = std::max(_abs(a), _abs(b));
                return grow * _sqrt(1.f + steepest * steepest) / first;
            };
            const float dx = spread(from.x, to.x), dy = spread(from.y, to.y);
            low.set(std::max(low.x, from.x - dx), std::max(low.y, from.y - dy));
            high.set(std::min(high.x, to.x + dx), std::min(high.y, to.y + dy));
            out.nearest = std::max(out.nearest, first);
        }
    }
    if (out.nearest <= 0.f)
        return false;

    const float left = low.x * project.i.x + project.k.x, right = high.x * project.i.x + project.k.x;
    const float bottom = low.y * project.j.y + project.k.y, top = high.y * project.j.y + project.k.y;
    if (left < -1.f || right > 1.f || bottom < -1.f || top > 1.f)
        return false;
    const auto pixel = [](float at, u32 size, float margin) {
        return u32(std::clamp(at * float(size) + margin, 0.f, float(size - 1)));
    };
    out.x0 = pixel(.5f + .5f * left, width, -1.f);
    out.x1 = pixel(.5f + .5f * right, width, 1.f);
    out.y0 = pixel(.5f - .5f * top, height, -1.f);
    out.y1 = pixel(.5f - .5f * bottom, height, 1.f);
    return true;
}

struct LampSightRules
{
    u32 misses, holds;
    float still, grow;

    void Read(const Tuning::Section& in)
    {
        in(misses, "misses", 1);
        in(holds, "holds");
        in(still, "still", 0.f);
        in(grow, "grow", 0.f);
    }
};
inline const Tuning::Table<LampSightRules> g_lamp_sight{"engine_lamps_sight"};

// What the answers say of a lamp.
struct LampSight
{
    Fvector eye{};
    Fsphere ball{};
    u32 frame{};
    u32 misses{};

    // Of the test asked in `at_frame`; the tests come in their order.
    void answer(bool seen, const Fvector& from, const Fsphere& volume, u32 at_frame)
    {
        if (seen || at_frame - frame > g_lamp_sight->holds)
            misses = 0;
        misses += !seen;
        eye = from;
        ball = volume;
        frame = at_frame;
    }

    // The direction of the view is no matter: what hides a volume that was on the screen whole hides it from the same place
    // wherever the player looks.
    bool hidden(const Fvector& from, const Fsphere& volume, u32 now) const
    {
        const LampSightRules& rules = *g_lamp_sight;
        return misses >= rules.misses && now - frame <= rules.holds && from.distance_to_sqr(eye) <= _sqr(rules.still) &&
            volume.P.distance_to(ball.P) + _abs(volume.R - ball.R) <= rules.still;
    }
};
} // namespace xray::render
