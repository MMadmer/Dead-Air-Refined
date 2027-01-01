// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The force of a blast on one thing. The thing is looked at in a few fixed points of its body, each from a point of its
// own of what explodes. The points weigh the same and stand so that their mean is the mean over the whole volumes.
#pragma once

#include "xrCore/_matrix.h"
#include "xrCore/_vector3d.h"
#include "xrCore/Tuning.h"

#include <array>
#include <span>

namespace combat
{
// configs\engine\explosions.ltx.
struct BlastRules
{
    float fades, small_thing;

    void Read(const Tuning::Section& in)
    {
        in(fades, "fades", 0.f);
        in(small_thing, "small_thing");
    }
};
inline const Tuning::Table<BlastRules> g_blast_body{"engine_blast_body"};

// What explodes: a box of its own, given by the halves of its three sides in the world.
struct BlastSource
{
    Fvector centre{};
    Fvector side, up, front;

    // A box along the axes of the world.
    static BlastSource box(const Fvector& centre, const Fvector& half);
    // The box of a thing that stands at `place`.
    static BlastSource box(const Fmatrix& place, const Fvector& centre, const Fvector& half);

    // Four corners of the box drawn towards its middle; every fourth point is the same one.
    [[nodiscard]] Fvector point(u32 i) const;
};

// A part of a body with a shape of its own.
struct BlastPart
{
    Fvector centre{}; // in the world
    float volume{};
};

// What the blast meets.
class BlastBody
{
public:
    static constexpr u32 most_points = 12;
    static constexpr u32 most_parts = 8;

    BlastBody() = default;
    // `volume` is what the thing fills of the box; 0 or more than the box: all of it.
    BlastBody(const Fmatrix& place, const Fvector& centre, const Fvector& half, float volume = 0.f);

    // A body of many parts is looked at in the largest of them.
    void look_at(std::span<BlastPart> parts);

    [[nodiscard]] std::span<const Fvector> points() const { return {m_points.data(), m_count}; }
    [[nodiscard]] bool contains(const Fvector& point) const;
    [[nodiscard]] const Fvector& middle() const { return m_middle; }
    // The place of its box nearest to a point: the point itself when the box holds it.
    [[nodiscard]] Fvector nearest(const Fvector& point) const;
    // The side it shows in that direction against its largest one: over 1 when it stands at an angle.
    [[nodiscard]] float shown(const Fvector& direction) const;

private:
    Fmatrix m_to_box{};
    Fvector m_middle{};
    Fvector m_axes[3];
    Fvector m_half{};
    Fvector m_faces{}; // the share each side of the box has in shown()
    std::array<Fvector, most_points> m_points;
    u32 m_count{};
};

// What is left of the blast at a distance; at `radius` it is a part of it that is given.
inline float blast_reach(const float distance, const float radius)
{
    const float reach = radius * radius;
    return reach / (g_blast_body->fades * distance * distance + reach);
}

// The share of the blast the body takes. `passage(from, direction, range)` is what of it gets along a ray to the body.
template <class Passage>
float blast_share(const BlastSource& source, const float radius, const BlastBody& body, Passage&& passage)
{
    if (body.contains(source.centre))
        return 1.f;
    float share = 0.f;
    u32 i = 0;
    for (const Fvector& to : body.points())
    {
        const Fvector from = source.point(i++);
        Fvector direction = Fvector().sub(to, from);
        const float range = direction.magnitude();
        if (range <= EPS_L || body.contains(from))
        {
            share += 1.f;
            continue;
        }
        direction.mul(1.f / range);
        share += body.shown(direction) * blast_reach(range, radius) * passage(from, direction, range);
    }
    return i ? share / float(i) : 0.f;
}

// The foot of the perpendicular from a point to the front of a triangle, when it falls inside.
bool foot_on(const Fvector& point, const Fvector (&triangle)[3], Fvector& foot, float& distance);
} // namespace combat
