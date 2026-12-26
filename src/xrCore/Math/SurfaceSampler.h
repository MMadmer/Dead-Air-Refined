// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Points strewn evenly over triangles. The first of them, however many, are as even as all of them together.
#pragma once

#include "xrCore/_vector3d.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

class SurfaceSampler
{
    std::vector<float> m_until; // the area of the triangles up to one, its own with it

public:
    struct Point
    {
        u32 triangle;
        float u, v; // the shares of its second and its third corner

        template <typename T>
        T between(const T& a, const T& b, const T& c) const
        {
            T made;
            made.mul(a, 1 - u - v);
            made.mad(b, u);
            made.mad(c, v);
            return made;
        }
    };

    void add(const Fvector& a, const Fvector& b, const Fvector& c)
    {
        Fvector normal;
        normal.crossproduct(Fvector().sub(b, a), Fvector().sub(c, a));
        const float area = normal.magnitude() * 0.5f;
        m_until.push_back(area_of_all() + (std::isfinite(area) ? area : 0));
    }

    float area_of_all() const { return m_until.empty() ? 0 : m_until.back(); }

    // The number of the point is any. There has to be some area.
    Point operator[](const u32 number) const
    {
        // Steps whose multiples fill a cube most evenly: powers of the root of x^4 = x + 1.
        const auto share = [number](const double step) {
            const double all = 0.5 + step * number;
            return float(all - std::floor(all));
        };
        const float at = share(0.8191725133961645) * area_of_all();
        const size_t triangle = std::min<size_t>(std::ranges::upper_bound(m_until, at) - m_until.begin(), m_until.size() - 1);
        float u = share(0.6710436067037893), v = share(0.5497004779019703);
        if (u + v > 1)
            u = 1 - u, v = 1 - v;
        return {u32(triangle), u, v};
    }
};
