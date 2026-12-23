// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "particle_domain.h"

#include "xrCore/_fbox.h"

namespace particles
{
float Sequence::normal(float sigma)
{
    if (sigma == 0.f)
        return 0.f;

    float y;
    do
    {
        y = -logf(unit());
    } while (unit() > expf(-_sqr(y - 1.0f) * 0.5f));

    constexpr float one_over_sigma_exp = 1.0f / 0.7975f;
    return (next(m_signs) & 1 ? y : -y) * sigma * one_over_sigma_exp;
}

bool Domain::contains(const Vector& at, Sequence& random) const
{
    switch (shape)
    {
    case Shape::Box: return !(at.x < p1.x || at.x > p2.x || at.y < p1.y || at.y > p2.y || at.z < p1.z || at.z > p2.z);
    case Shape::Plane: return at * p2 >= -radius1; // the side its normal points to
    case Shape::Sphere:
    {
        const float r2 = (at - p1).length2();
        return r2 <= radius1Sqr && r2 >= radius2Sqr;
    }
    case Shape::Cylinder:
    case Shape::Cone:
    {
        // How far along the axis, 0 at its base and 1 at its tip, then how far off it: a cone's radii grow from p1 on.
        // radius2Sqr is 1 over the squared length of the axis here.
        const Vector from = at - p1;
        const float along = (p2 * from) * radius2Sqr;
        if (along < 0.0f || along > 1.0f)
            return false;
        const float r2 = (from - p2 * along).length2();
        if (shape == Shape::Cone)
            return r2 <= _sqr(along * radius1) && r2 >= _sqr(along * radius2);
        return r2 <= radius1Sqr && r2 >= _sqr(radius2);
    }
    case Shape::Blob: return random.unit() < expf((at - p1).length2() * radius2Sqr) * radius2;
    default: return false;
    }
}

Vector Domain::generate(Sequence& random) const
{
    switch (shape)
    {
    case Shape::Point:
    case Shape::Plane: return p1;
    case Shape::Line: return p1 + p2 * random.unit();
    case Shape::Box:
    {
        const float x = random.unit(), y = random.unit(), z = random.unit();
        return {p1.x + (p2.x - p1.x) * x, p1.y + (p2.y - p1.y) * y, p1.z + (p2.z - p1.z) * z};
    }
    case Shape::Triangle:
    {
        const float r1 = random.unit(), r2 = random.unit();
        return r1 + r2 < 1.0f ? p1 + u * r1 + v * r2 : p1 + u * (1.0f - r1) + v * (1.0f - r2);
    }
    case Shape::Rectangle:
    {
        const float r1 = random.unit(), r2 = random.unit();
        return p1 + u * r1 + v * r2;
    }
    case Shape::Sphere:
    {
        const float z = random.unit(), y = random.unit(), x = random.unit();
        Vector way(x - 0.5f, y - 0.5f, z - 0.5f);
        way.normalize_safe();
        return p1 + way * (radius1 == radius2 ? radius1 : radius2 + random.unit() * (radius1 - radius2));
    }
    case Shape::Cylinder:
    case Shape::Cone:
    {
        const float along = random.unit();
        const float angle = random.unit() * 2.0f * M_PI;
        const float r = (radius2 + random.unit() * (radius1 - radius2)) * (shape == Shape::Cone ? along : 1.f);
        return p1 + p2 * along + u * (r * _cos(angle)) + v * (r * _sin(angle));
    }
    case Shape::Blob:
    {
        const float x = random.normal(radius1), y = random.normal(radius1), z = random.normal(radius1);
        return {p1.x + x, p1.y + y, p1.z + z};
    }
    case Shape::Disc:
    {
        const float angle = random.unit() * 2.0f * M_PI;
        const float r = radius2 + random.unit() * (radius1 - radius2);
        return p1 + u * (r * _cos(angle)) + v * (r * _sin(angle));
    }
    }
    return {0.f, 0.f, 0.f};
}

Domain Domain::placed(const Fmatrix& frame) const
{
    Domain to = *this;
    if (shape == Shape::Box)
    {
        Fbox from, box;
        from.set(p1, p2);
        box.xform(from, frame);
        to.p1 = Vector(box.vMin);
        to.p2 = Vector(box.vMax);
        return to;
    }

    frame.transform_tiny(to.p1, p1);
    switch (shape)
    {
    case Shape::Plane:
        frame.transform_dir(to.p2, p2);
        to.radius1 = -(to.p1 * to.p2);
        break;
    case Shape::Line: frame.transform_dir(to.p2, p2); break;
    case Shape::Cylinder:
    case Shape::Cone:
    case Shape::Rectangle:
    case Shape::Triangle:
    case Shape::Disc:
        frame.transform_dir(to.p2, p2);
        frame.transform_dir(to.u, u);
        frame.transform_dir(to.v, v);
        break;
    default: break;
    }
    return to;
}

Domain Domain::turned(const Fmatrix& frame) const
{
    Fmatrix turn = frame;
    turn.c.set(0.f, 0.f, 0.f);
    return placed(turn);
}
} // namespace particles
