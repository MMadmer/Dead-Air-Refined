// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverBody.h"

namespace Solver
{
namespace
{
void add_moment(Fmatrix33& inertia, const Fvector& axis, float moment)
{
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            inertia.m[row][column] += moment * axis[row] * axis[column];
}

// The same mass gathered in one point as far from the center as `arm`.
void add_point(Fmatrix33& inertia, const Fvector& arm, float amount)
{
    const float far2 = arm.square_magnitude();
    for (int axis = 0; axis < 3; ++axis)
        inertia.m[axis][axis] += amount * far2;
    add_moment(inertia, arm, -amount);
}

float volume(const Fobb& box) { return 8.f * box.m_halfsize.x * box.m_halfsize.y * box.m_halfsize.z; }
float volume(const Fsphere& ball) { return 4.f / 3.f * PI * ball.R * ball.R * ball.R; }
float volume(const Fcylinder& cylinder) { return PI * cylinder.m_radius * cylinder.m_radius * cylinder.m_height; }

Mass mass_of(const Fobb& box, float amount)
{
    Mass mass{amount, box.m_translate};
    const Fvector& half = box.m_halfsize;
    const float x2 = half.x * half.x, y2 = half.y * half.y, z2 = half.z * half.z;
    add_moment(mass.inertia, box.m_rotate.i, amount / 3.f * (y2 + z2));
    add_moment(mass.inertia, box.m_rotate.j, amount / 3.f * (x2 + z2));
    add_moment(mass.inertia, box.m_rotate.k, amount / 3.f * (x2 + y2));
    return mass;
}

Mass mass_of(const Fsphere& ball, float amount)
{
    Mass mass{amount, ball.P};
    for (int axis = 0; axis < 3; ++axis)
        mass.inertia.m[axis][axis] = 0.4f * amount * ball.R * ball.R;
    return mass;
}

Mass mass_of(const Fcylinder& cylinder, float amount)
{
    Mass mass{amount, cylinder.m_center};
    const float radius2 = cylinder.m_radius * cylinder.m_radius;
    const float along = 0.5f * amount * radius2;
    const float across = amount / 12.f * (3.f * radius2 + cylinder.m_height * cylinder.m_height);
    for (int axis = 0; axis < 3; ++axis)
        mass.inertia.m[axis][axis] = across;
    add_moment(mass.inertia, cylinder.m_direction, along - across);
    return mass;
}
} // namespace

float volume(const Part& part)
{
    return std::visit([](const auto& form) { return volume(form); }, part.form);
}

Mass Mass::of(const Part& part, float amount)
{
    return std::visit([amount](const auto& form) { return mass_of(form, amount); }, part.form);
}

Mass Mass::of(std::span<const Part> parts, float amount)
{
    float whole = 0.f;
    for (const Part& part : parts)
        whole += volume(part);
    Mass mass;
    for (const Part& part : parts)
        mass.add(of(part, amount * volume(part) / whole));
    return mass;
}

Mass Mass::about(const Fvector& point) const
{
    Mass mass = *this;
    add_point(mass.inertia, Fvector().sub(center, point), amount);
    mass.center = point;
    return mass;
}

Mass Mass::seen_from(const Fmatrix& place) const
{
    const Fvector* const axes[]{&place.i, &place.j, &place.k};
    Mass mass{amount};
    place.transform_tiny(mass.center, center);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            for (int one = 0; one < 3; ++one)
                for (int other = 0; other < 3; ++other)
                    mass.inertia.m[row][column] += (*axes[one])[row] * inertia.m[one][other] * (*axes[other])[column];
    return mass;
}

Fvector Mass::turned_by(const Fvector& torque) const
{
    const Fvector a = Fvector().crossproduct(inertia.j, inertia.k);
    const Fvector b = Fvector().crossproduct(inertia.k, inertia.i);
    const Fvector c = Fvector().crossproduct(inertia.i, inertia.j);
    const float det = inertia.i.dotproduct(a);
    if (det <= 0.f)
        return {};
    return Fvector().mul(a, torque.x).mad(b, torque.y).mad(c, torque.z).div(det);
}

Fvector Mass::torque_for(const Fvector& acceleration) const
{
    return Fvector().mul(inertia.i, acceleration.x).mad(inertia.j, acceleration.y).mad(inertia.k, acceleration.z);
}

void Mass::add(const Mass& other)
{
    const float whole = amount + other.amount;
    if (whole <= 0.f)
        return;
    const Fvector arm = Fvector().sub(other.center, center);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            inertia.m[row][column] += other.inertia.m[row][column];
    // Both about the center they have together: their own distances from it go as the other's mass.
    add_point(inertia, arm, amount * other.amount / whole);
    center.mad(arm, other.amount / whole);
    amount = whole;
}

void Mass::take(const Mass& part)
{
    const float rest = amount - part.amount;
    if (rest <= 0.f)
    {
        *this = {};
        return;
    }
    const Fvector arm = Fvector().sub(center, part.center).mul(amount / rest); // from the part to what is left
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            inertia.m[row][column] -= part.inertia.m[row][column];
    add_point(inertia, arm, -part.amount * rest / amount);
    center.add(part.center, arm);
    amount = rest;
}
} // namespace Solver
