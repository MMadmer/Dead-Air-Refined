// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The frame a body moves in. "Up" belongs to the body, never to the world: (0, 1, 0) for what walks on the ground, the
// normal of the surface for what crawls over walls and ceilings, its own for what flies or drives. Code that moves,
// turns, aims or looks for a body asks the frame - along(), flat(), height() - and never reads a component y.
#pragma once

#include "xrCore/xrCore.h"

enum class SupportKind : u8
{
    None, // falls, or holds itself (see Locomotion)
    Ground,
    Surface, // a wall or a ceiling
    Air,
    Water,
    Seat, // carried by another object
};

enum class Locomotion : u8
{
    Walk,
    Ladder,
    Surface,
    Fly,
    Swim,
    Wheels,
    Seat,
    Forced, // an impulse, a scripted or an animated move
};

struct BodyFrame
{
    Fvector position{};
    Fvector up{0.f, 1.f, 0.f};
    Fvector forward{0.f, 0.f, 1.f}; // unit, square to up
    Fvector velocity{};
    // What it stands on, or hangs from.
    SupportKind support{SupportKind::None};
    u16 support_object{u16(-1)};
    Fvector support_normal{0.f, 1.f, 0.f};
    Fvector support_velocity{};

    float height(const Fvector& v) const { return v.dotproduct(up); }
    Fvector flat(const Fvector& v) const { return Fvector().mad(v, up, -v.dotproduct(up)); }
    Fvector right() const { return Fvector().crossproduct(up, forward); }

    Fmatrix matrix() const
    {
        Fmatrix m;
        m.identity();
        m.i.set(right());
        m.j.set(up);
        m.k.set(forward);
        m.c.set(position);
        return m;
    }

    // Turns the frame onto another up, keeping the heading as near as it gets.
    void turn_to(const Fvector& new_up)
    {
        const Fvector r = right();
        up.set(new_up);
        Fvector f = flat(forward);
        if (f.square_magnitude() < 1e-6f)
            f.crossproduct(r, up);
        forward.normalize(f);
    }
};
