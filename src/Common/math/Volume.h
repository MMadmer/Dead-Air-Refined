// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_fbox.h"
#include "xrCore/_matrix.h"
#include "xrCore/_sphere.h"
#include "xrCore/_vector3d_ext.h"
#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <cfloat>

// The region a trigger, an anomaly or a restrictor takes: balls and boxes, in the space of the object it belongs to. It
// does not change once it is made, so it is asked from any thread, with points of that space.
class Volume
{
public:
    class Part
    {
    public:
        explicit Part(const Fsphere& sphere) : m_centre(sphere.P), m_radius(sphere.R), m_ball(true) {}

        // The matrix takes a cube half a metre each way from its middle to the box, as levels keep boxes.
        explicit Part(const Fmatrix& cube) : m_centre(cube.c)
        {
            m_edge[0].mul(cube.i, .5f);
            m_edge[1].mul(cube.j, .5f);
            m_edge[2].mul(cube.k, .5f);
            for (int i = 0; i < 3; ++i)
            {
                const Fvector& next = m_edge[(i + 1) % 3];
                const Fvector& last = m_edge[(i + 2) % 3];
                Fvector& face = m_face[i];
                face.crossproduct(next, last);
                if (face.magnitude() < EPS_S)
                    face = m_edge[i];
                face.normalize_safe();
                m_half[i] = std::abs(m_edge[i].dotproduct(face));
                m_slanted |= std::abs(next.dotproduct(last)) > 1e-3f * next.magnitude() * last.magnitude();
            }

            for (const float side : { -1.f, 1.f })
            {
                Fvector diagonal = Fvector(m_edge[0]).mad(m_edge[1], side);
                for (const float up : { -1.f, 1.f })
                    m_radius = std::max(m_radius, Fvector(diagonal).mad(m_edge[2], up).magnitude());
            }
        }

        bool ball() const { return m_ball; }
        const Fvector& centre() const { return m_centre; }
        // Of the ball, or of the one round the box.
        float radius() const { return m_radius; }
        // The longest side of a box; a ball is as long as it is wide.
        float length() const
        {
            if (m_ball)
                return 2.f * m_radius;
            return 2.f * std::max({ m_edge[0].magnitude(), m_edge[1].magnitude(), m_edge[2].magnitude() });
        }
        // Takes a cube half a metre each way from its middle to the box, or to the box round the ball.
        Fmatrix cube() const
        {
            Fmatrix cube;
            cube.scale(2.f * m_radius, 2.f * m_radius, 2.f * m_radius);
            if (!m_ball)
            {
                cube.i.mul(m_edge[0], 2.f);
                cube.j.mul(m_edge[1], 2.f);
                cube.k.mul(m_edge[2], 2.f);
            }
            cube.c = m_centre;
            return cube;
        }

        // To the surface; less than nothing within it.
        float distance(const Fvector& point) const
        {
            Fvector way;
            way.sub(point, m_centre);
            if (m_ball)
                return way.magnitude() - m_radius;

            Fvector out; // of each pair of faces
            for (int i = 0; i < 3; ++i)
                out[i] = std::abs(way.dotproduct(m_face[i])) - m_half[i];
            const float farthest = std::max({ out.x, out.y, out.z });
            if (farthest <= 0.f)
                return farthest;
            if (m_slanted)
                return beyond_edges(way);
            return Fvector{ std::max(out.x, 0.f), std::max(out.y, 0.f), std::max(out.z, 0.f) }.magnitude();
        }

        bool touches(const Fsphere& sphere) const
        {
            if (m_ball)
                return !!sphere.intersect(Fsphere{ m_centre, m_radius });
            return distance(sphere.P) <= sphere.R;
        }

        // How far along the ray it is met, no farther than `range`; from within, a ball is met where the ray leaves it and
        // a box at once. Nothing when it is missed.
        bool meets(const Fvector& start, const Fvector& direction, float& range, bool& from_within) const
        {
            if (m_ball)
            {
                const auto met = Fsphere{ m_centre, m_radius }.intersect(start, direction, range);
                from_within = met == Fsphere::rpOriginInside;
                return met != Fsphere::rpNone;
            }

            Fvector way;
            way.sub(start, m_centre);
            float enters = 0.f, leaves = range;
            for (int i = 0; i < 3; ++i)
            {
                const float place = way.dotproduct(m_face[i]);
                const float speed = direction.dotproduct(m_face[i]);
                if (std::abs(speed) < FLT_MIN)
                {
                    if (std::abs(place) > m_half[i])
                        return false;
                    continue;
                }
                const float side = speed > 0.f ? m_half[i] : -m_half[i];
                enters = std::max(enters, (-side - place) / speed);
                leaves = std::min(leaves, (side - place) / speed);
            }
            if (enters > leaves)
                return false;
            from_within = enters <= 0.f;
            range = enters;
            return true;
        }

        void extend(Fbox& box) const
        {
            Fvector reach{ m_radius, m_radius, m_radius };
            if (!m_ball)
                for (int i = 0; i < 3; ++i)
                    reach[i] = std::abs(m_edge[0][i]) + std::abs(m_edge[1][i]) + std::abs(m_edge[2][i]);
            box.modify(Fvector(m_centre).sub(reach));
            box.modify(Fvector(m_centre).add(reach));
        }

    private:
        // To a box whose faces do not stand square: its nearest place is come to along one edge after another.
        float beyond_edges(Fvector way) const
        {
            Fvector share{};
            for (int turn = 0; turn < 32; ++turn)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const float length = m_edge[i].square_magnitude();
                    if (length < EPS_S)
                        continue;
                    const float next = std::clamp(share[i] + way.dotproduct(m_edge[i]) / length, -1.f, 1.f);
                    way.mad(m_edge[i], share[i] - next);
                    share[i] = next;
                }
            }
            return way.magnitude();
        }

        Fvector m_centre;
        Fvector m_edge[3]{}; // of a box: from the centre to the middles of three of its faces
        Fvector m_face[3]{}; // which way they look
        Fvector m_half{};    // how far off the centre they are
        float m_radius{};
        bool m_ball{};
        bool m_slanted{};
    };

    // A point of the world in the space of an object that stands there: objects turn and move, and never stretch.
    static Fvector to_space_of(const Fmatrix& place, const Fvector& point)
    {
        Fvector way;
        way.sub(point, place.c);
        return { way.dotproduct(place.i), way.dotproduct(place.j), way.dotproduct(place.k) };
    }

    void add(const Part& part)
    {
        m_parts.push_back(part);
        m_box.invalidate();
        for (const Part& each : m_parts)
            each.extend(m_box);
        if (m_parts.size() == 1 && part.ball())
            m_ball.set(part.centre(), part.radius());
        else
            m_box.getsphere(m_ball.P, m_ball.R);
    }

    const xr_vector<Part>& parts() const { return m_parts; }
    const Fbox& box() const { return m_box; }
    // Round the whole; a volume of one ball is it.
    const Fsphere& ball() const { return m_ball; }

    // The part whose surface is the nearest, and how far it is; null for a volume without parts.
    const Part* nearest(const Fvector& point, float& distance) const
    {
        const Part* nearest = nullptr;
        distance = FLT_MAX;
        for (const Part& part : m_parts)
        {
            if (const float away = part.distance(point); away < distance)
            {
                distance = away;
                nearest = &part;
            }
        }
        return nearest;
    }

    // To the surface; less than nothing within it.
    float distance(const Fvector& point) const
    {
        float distance;
        nearest(point, distance);
        return distance;
    }

    bool touches(const Fsphere& sphere) const
    {
        if (m_parts.size() > 1 && !m_ball.intersect(sphere))
            return false;
        return std::ranges::any_of(m_parts, [&](const Part& part) { return part.touches(sphere); });
    }

private:
    xr_vector<Part> m_parts;
    Fbox m_box{};
    Fsphere m_ball{};
};
