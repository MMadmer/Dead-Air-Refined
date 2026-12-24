// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body passes others that move: the velocity nearest to the one it wants by which it meets nobody for some seconds,
// when each of them that gives way does the same.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/FixedVector.h"

#include <optional>
#include <span>

namespace Nav
{
struct Traveller
{
    Fvector position;
    Fvector velocity;
    float radius;
    bool yields{true}; // it gives way as well
};

class Avoidance
{
public:
    // Seconds ahead, and metres a second it can go. Who is on a surface goes along it and says its "up".
    Avoidance(const Traveller& self, float horizon, float fastest, const Fvector* up = nullptr);

    // Of more than it can mind the nearest ones count.
    void mind(const Traveller& other);
    // Something stands there: that way it goes no faster than so.
    void hold_back(const Fvector& way, float speed);

    // It keeps the speed of the wanted one where it can. Where everybody cannot be passed it meets them as late as it can.
    Fvector velocity(const Fvector& wanted) const;

private:
    static constexpr u32 Most = 16, MostWalls = 6;

    // What lies along the normal from so far on.
    struct HalfSpace
    {
        Fvector normal;
        float offset;
    };
    // Where some of them end: a plane, a line or a place, by normals at right angles.
    struct Flat
    {
        HalfSpace sides[3]{};
        u32 count{};
    };
    struct Other
    {
        HalfSpace open;
        float distance;
    };

    const Traveller m_self;
    const float m_horizon;
    const float m_fastest;
    Flat m_surface;
    svector<Other, Most> m_others; // in an order of chance
    u32 m_chance{};
    svector<HalfSpace, MostWalls> m_walls;

    Fvector along_surface(const Fvector& way) const;
    // With the others allowed to come nearer than they should.
    std::optional<Fvector> nearest(const Fvector& wanted, float allowance) const;
    std::optional<Fvector> nearest(std::span<const HalfSpace> limits, const Flat& flat, const Fvector& wanted) const;
    // The nearest one is slower than the wanted one; this one goes about that way as fast as it may.
    std::optional<Fvector> fast(const Fvector& wanted) const;
};
} // namespace Nav
