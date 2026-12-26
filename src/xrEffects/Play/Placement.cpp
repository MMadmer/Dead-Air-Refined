// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Placement.h"

#include <cmath>

namespace effects
{
Placement Placement::of(const Fmatrix& matrix)
{
    Placement made;
    made.position = matrix.c;
    Fvector axes[3]{matrix.i, matrix.j, matrix.k};
    float* const scale = &made.scale.x;
    for (u32 i = 0; i < 3; ++i)
    {
        scale[i] = axes[i].magnitude();
        if (scale[i] > 1e-8f)
            axes[i].div(scale[i]);
        else
            axes[i].set(i == 0, i == 1, i == 2);
    }
    // A mirrored matrix is a turn and a scale below zero.
    if (axes[0].dotproduct(Fvector().crossproduct(axes[1], axes[2])) < 0)
    {
        axes[0].invert();
        scale[0] = -scale[0];
    }
    const Fvector &x = axes[0], &y = axes[1], &z = axes[2];
    // From the largest of the four numbers, which never is close to zero.
    const float whole = 1 + x.x + y.y + z.z, of_x = 1 + x.x - y.y - z.z, of_y = 1 - x.x + y.y - z.z, of_z = 1 - x.x - y.y + z.z;
    Fvector4& q = made.rotation;
    if (whole >= std::max({of_x, of_y, of_z}))
        q.set(y.z - z.y, z.x - x.z, x.y - y.x, whole);
    else if (of_x >= std::max(of_y, of_z))
        q.set(of_x, y.x + x.y, z.x + x.z, y.z - z.y);
    else if (of_y >= of_z)
        q.set(y.x + x.y, of_y, z.y + y.z, z.x - x.z);
    else
        q.set(z.x + x.z, z.y + y.z, of_z, x.y - y.x);
    const float size = 1 / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q.set(q.x * size, q.y * size, q.z * size, q.w * size);
    return made;
}

Fvector Placement::way(const Fvector& local) const
{
    const Fvector axis{rotation.x, rotation.y, rotation.z};
    Fvector t = Fvector().crossproduct(axis, local);
    t.mul(2);
    Fvector made = Fvector().crossproduct(axis, t);
    return made.add(local).mad(t, rotation.w);
}

Fvector Placement::point(const Fvector& local) const { return way(Fvector().mul(local, scale)).add(position); }

Fvector Placement::inner_point(const Fvector& point) const
{
    const Placement back{{}, {-rotation.x, -rotation.y, -rotation.z, rotation.w}, {1, 1, 1}};
    const auto part = [](const float x, const float size) { return size != 0 ? x / size : 0.f; };
    const Fvector turned = back.way(Fvector().sub(point, position));
    return {part(turned.x, scale.x), part(turned.y, scale.y), part(turned.z, scale.z)};
}

Placement Placement::of_inner(const Placement& inner) const
{
    const Fvector4 &a = rotation, &b = inner.rotation;
    Placement made;
    made.position = point(inner.position);
    made.rotation.set(a.w * b.x + b.w * a.x + a.y * b.z - a.z * b.y, a.w * b.y + b.w * a.y + a.z * b.x - a.x * b.z,
        a.w * b.z + b.w * a.z + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
    made.scale.mul(scale, inner.scale);
    return made;
}
} // namespace effects
