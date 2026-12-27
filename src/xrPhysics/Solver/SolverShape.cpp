// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "SolverShape.h"

// All shapes the solver makes are seen here, by the linker too: a virtual function of JPH::Shape no override of which it
// sees is called directly, and Jolt itself is compiled without whole-program optimisation.
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

namespace Solver
{
namespace
{
// The solver rounds the edges of a form by this much, within its size; a small thing less, not to become a ball.
constexpr float edge_round = 0.01f;
// A model may hold a form without a thickness.
constexpr float least_half_size = 0.001f;

float rounded(float least) { return std::min(edge_round, 0.5f * least); }

struct PlacedForm
{
    JPH::Vec3 at;
    JPH::Quat turn;
    JPH::Ref<JPH::Shape> shape;
};

PlacedForm placed_form(const Fobb& box)
{
    const Fvector& i = box.m_rotate.i;
    const Fvector& j = box.m_rotate.j;
    const JPH::Vec3 half = JPH::Vec3::sMax(to_jolt(box.m_halfsize), JPH::Vec3::sReplicate(least_half_size));
    // A box is its own mirror image: the third axis is taken from the two others, and the axes always make a turn.
    return {to_jolt(box.m_translate), turn_of(i, j, Fvector().crossproduct(i, j)),
        new JPH::BoxShape(half, rounded(half.ReduceMin()))};
}

PlacedForm placed_form(const Fsphere& ball)
{
    return {to_jolt(ball.P), JPH::Quat::sIdentity(), new JPH::SphereShape(std::max(ball.R, least_half_size))};
}

PlacedForm placed_form(const Fcylinder& cylinder)
{
    const float half = std::max(0.5f * cylinder.m_height, least_half_size);
    const float radius = std::max(cylinder.m_radius, least_half_size);
    const JPH::Vec3 axis = to_jolt(cylinder.m_direction).NormalizedOr(JPH::Vec3::sAxisY());
    return {to_jolt(cylinder.m_center), JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), axis),
        new JPH::CylinderShape(half, radius, rounded(std::min(half, radius)))};
}
} // namespace

JPH::ShapeRefC shape_of(std::span<const Part> parts, const Fvector& center)
{
    if (parts.empty())
        return new JPH::EmptyShape(to_jolt(center));
    JPH::StaticCompoundShapeSettings settings;
    for (const Part& part : parts)
    {
        PlacedForm form = std::visit([](const auto& of) { return placed_form(of); }, part.form);
        form.shape->SetUserData(part_data(part));
        settings.AddShape(form.at, form.turn, form.shape.GetPtr());
    }
    const JPH::ShapeSettings::ShapeResult whole = settings.Create();
    R_ASSERT2(whole.IsValid(), whole.HasError() ? whole.GetError().c_str() : "a shape without a cause");
    const JPH::ShapeRefC shape = whole.Get();
    const JPH::Vec3 shift = to_jolt(center) - shape->GetCenterOfMass();
    if (shift.IsNearZero(1.0e-10f))
        return shape;
    return new JPH::OffsetCenterOfMassShape(shape, shift);
}
} // namespace Solver
