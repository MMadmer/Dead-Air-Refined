// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SkeletonCollider.h"

#include "xrCDB/xr_collide_defs.h"

#include <algorithm>
#include <bit>
#include <emmintrin.h>

namespace
{
// The tests of the shapes and of what is around them round in places of their own: by less than this, metres.
constexpr float ROUNDING = 0.01f;
// From afar a ball or a cylinder is met by a ray that passes it by a little: its test loses this share of the square of the
// way to it, and with that at most its root of the way itself.
constexpr float LOST = 1e-6f, LOST_WAY = 1e-3f;

constexpr u32 AT_ONCE = 4;

// The ball around the shape: its middle and radius.
Fsphere ball_of(const SkeletonCollider::Shape& shape)
{
    switch (shape.type)
    {
    case SBoneShape::stBox:
    {
        // A frame may lean: the farthest of the corners counts, and those across the middle are as far.
        const Fvector x = Fvector().mul(shape.box.frame.i, shape.box.half.x);
        const Fvector y = Fvector().mul(shape.box.frame.j, shape.box.half.y);
        const Fvector z = Fvector().mul(shape.box.frame.k, shape.box.half.z);
        float square = 0.f;
        for (const float up : {-1.f, 1.f})
            for (const float aside : {-1.f, 1.f})
                square = std::max(square, Fvector(x).mad(y, up).mad(z, aside).square_magnitude());
        return {shape.box.frame.c, _sqrt(square)};
    }
    case SBoneShape::stSphere: return shape.s_sphere;
    default:
    {
        // The cylinder's test takes its measures along the axis as it is: a shorter one makes it larger.
        const Fcylinder& cylinder = shape.c_cylinder;
        const float axis = std::min(cylinder.m_direction.magnitude(), 1.f), half = cylinder.m_height * .5f;
        return {cylinder.m_center, _sqrt(cylinder.m_radius * cylinder.m_radius + half * half) / axis};
    }
    }
}
} // namespace

const Fvector& SkeletonCollider::Shape::center() const
{
    switch (type)
    {
    case SBoneShape::stBox: return box.frame.c;
    case SBoneShape::stSphere: return s_sphere.P;
    default: return c_cylinder.m_center;
    }
}

Fvector SkeletonCollider::Shape::normal(const Fvector& point) const
{
    switch (type)
    {
    case SBoneShape::stBox:
    {
        // The face the point lies on is the one it is the least inside of.
        Fmatrix to_box;
        if (!to_box.invert_b(box.frame))
            return {0.f, 0.f, 0.f};
        Fvector local;
        to_box.transform_tiny(local, point);
        int axis = 0;
        for (int i = 1; i < 3; ++i)
        {
            if (_abs(local[i]) - box.half[i] > _abs(local[axis]) - box.half[axis])
                axis = i;
        }
        const float side = local[axis] < 0.f ? -1.f : 1.f;
        return Fvector{to_box.i[axis], to_box.j[axis], to_box.k[axis]}.mul(side);
    }
    case SBoneShape::stSphere: return Fvector().sub(point, s_sphere.P);
    default:
    {
        const Fvector& axis = c_cylinder.m_direction;
        const Fvector from_center = Fvector().sub(point, c_cylinder.m_center);
        const float height = from_center.dotproduct(axis);
        const Fvector aside = Fvector().mad(from_center, axis, -height);
        if (_abs(height) - c_cylinder.m_height * .5f > aside.magnitude() - c_cylinder.m_radius)
            return Fvector().mul(axis, height < 0.f ? -1.f : 1.f);
        return aside;
    }
    }
}

bool SkeletonCollider::Shape::ray(const Fvector& start, const Fvector& dir, float& range, bool cull) const
{
    switch (type)
    {
    case SBoneShape::stBox:
    {
        Fmatrix to_box;
        if (!to_box.invert_b(box.frame))
            return false;
        Fvector from, along, met;
        to_box.transform_tiny(from, start);
        to_box.transform_dir(along, dir);
        Fbox sides = {{-box.half.x, -box.half.y, -box.half.z}, {box.half.x, box.half.y, box.half.z}};
        const Fbox::ERP_Result result = sides.Pick2(from, along, met);
        if (result != Fbox::rpOriginOutside && (cull || result != Fbox::rpOriginInside))
            return false;
        // An animation may have scaled the bone: the way is measured in the world.
        Fvector way;
        box.frame.transform_dir(way, met.sub(from));
        const float square = way.square_magnitude();
        if (!(square < range * range))
            return false;
        range = _sqrt(square);
        return true;
    }
    case SBoneShape::stSphere:
    {
        const Fsphere::ERP_Result result = s_sphere.intersect(start, dir, range);
        return result == Fsphere::rpOriginOutside || (!cull && result == Fsphere::rpOriginInside);
    }
    default:
    {
        const Fcylinder::ERP_Result result = c_cylinder.intersect(start, dir, range);
        return result == Fcylinder::rpOriginOutside || (!cull && result == Fcylinder::rpOriginInside);
    }
    }
}

void SkeletonCollider::clear()
{
    m_shapes.clear();
    settle();
}

void SkeletonCollider::add(u16 bone, const SBoneShape& shape)
{
    const bool known = shape.type == SBoneShape::stBox || shape.type == SBoneShape::stSphere || shape.type == SBoneShape::stCylinder;
    if (known && !shape.flags.is(SBoneShape::sfNoPickable))
        m_shapes.emplace_back(bone, shape.type);
}

bool SkeletonCollider::place(u32 index, const SBoneShape& shape, const Fmatrix& bone, const Fmatrix& body)
{
    Shape& placed = m_shapes[index];
    switch (placed.type)
    {
    case SBoneShape::stBox:
    {
        Fmatrix box, in_body;
        shape.box.xform_get(box);
        in_body.mul_43(bone, box);
        placed.box.frame.mul_43(body, in_body);
        placed.box.half = shape.box.m_halfsize;
        placed.collapsed = _abs(Fvector().crossproduct(placed.box.frame.j, placed.box.frame.k).dotproduct(placed.box.frame.i)) <= flt_zero;
        break;
    }
    case SBoneShape::stSphere:
        bone.transform_tiny(placed.s_sphere.P, shape.sphere.P);
        body.transform_tiny(placed.s_sphere.P);
        placed.s_sphere.R = shape.sphere.R;
        break;
    default:
    {
        Fcylinder& cylinder = placed.c_cylinder;
        bone.transform_tiny(cylinder.m_center, shape.cylinder.m_center);
        body.transform_tiny(cylinder.m_center);
        bone.transform_dir(cylinder.m_direction, shape.cylinder.m_direction);
        body.transform_dir(cylinder.m_direction);
        cylinder.m_height = shape.cylinder.m_height;
        cylinder.m_radius = shape.cylinder.m_radius;
        break;
    }
    }
    return placed.valid();
}

void SkeletonCollider::settle()
{
    m_balls.resize((m_shapes.size() + AT_ONCE - 1) / AT_ONCE);
    m_box.invalidate();
    for (u32 i = 0; i < m_balls.size() * AT_ONCE; ++i)
    {
        Balls& balls = m_balls[i / AT_ONCE];
        const u32 lane = i % AT_ONCE;
        if (i >= m_shapes.size() || !m_shapes[i].valid())
        {
            balls.at[0][lane] = balls.at[1][lane] = balls.at[2][lane] = 0.f;
            balls.square[lane] = -type_max<float>;
            continue;
        }
        const Fsphere ball = ball_of(m_shapes[i]);
        const float radius = ball.R + ROUNDING;
        balls.at[0][lane] = ball.P.x;
        balls.at[1][lane] = ball.P.y;
        balls.at[2][lane] = ball.P.z;
        balls.square[lane] = radius * radius;
        m_box.modify(Fvector().sub(ball.P, radius));
        m_box.modify(Fvector().add(ball.P, radius));
    }
}

const SkeletonCollider::Shape* SkeletonCollider::find(u16 bone) const
{
    const auto it = std::ranges::lower_bound(m_shapes, bone, {}, &Shape::elem_id);
    return it != m_shapes.end() && it->elem_id == bone ? &*it : nullptr;
}

// Whether the ray comes into the box around the shapes before it has gone `last` times its direction.
bool SkeletonCollider::may_meet(const Fvector& start, const Fvector& dir, float last) const
{
    const float around = LOST_WAY * start.distance_to(m_box.vMin);
    float enters = 0.f, leaves = last;
    for (int axis = 0; axis < 3; ++axis)
    {
        const float from = (m_box.vMin[axis] - around - start[axis]) / dir[axis];
        const float to = (m_box.vMax[axis] + around - start[axis]) / dir[axis];
        // The one that may be no number stands second: along a side a ray is bounded by nothing.
        enters = std::max(enters, std::min(from, to));
        leaves = std::min(leaves, std::max(from, to));
    }
    return enters <= leaves;
}

bool SkeletonCollider::ray(const collide::ray_defs& ray, IGameObject* owner, collide::rq_results& found) const
{
    // The box's test measures the way in metres, the others in lengths of the direction: the longer of the two counts.
    const float square = ray.dir.square_magnitude();
    const float last = ray.range * std::max(1.f, 1.f / _sqrt(square));
    if (m_shapes.empty() || !may_meet(ray.start, ray.dir, last))
        return false;

    const __m128 start[3]{_mm_set1_ps(ray.start.x), _mm_set1_ps(ray.start.y), _mm_set1_ps(ray.start.z)};
    const __m128 dir[3]{_mm_set1_ps(ray.dir.x), _mm_set1_ps(ray.dir.y), _mm_set1_ps(ray.dir.z)};
    const __m128 inverse = _mm_set1_ps(1.f / square), end = _mm_set1_ps(last), lost = _mm_set1_ps(LOST);
    const auto dot = [](const __m128 (&a)[3], const __m128 (&b)[3]) {
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a[0], b[0]), _mm_mul_ps(a[1], b[1])), _mm_mul_ps(a[2], b[2]));
    };

    bool met = false;
    for (u32 block = 0; block < m_balls.size(); ++block)
    {
        const Balls& balls = m_balls[block];
        __m128 aside[3];
        for (u32 axis = 0; axis < 3; ++axis)
            aside[axis] = _mm_sub_ps(_mm_load_ps(balls.at[axis]), start[axis]);
        const __m128 square_reach = _mm_add_ps(_mm_load_ps(balls.square), _mm_mul_ps(dot(aside, aside), lost));
        // The point of the way that is the nearest to the ball.
        const __m128 at = _mm_min_ps(_mm_max_ps(_mm_mul_ps(dot(aside, dir), inverse), _mm_setzero_ps()), end);
        for (u32 axis = 0; axis < 3; ++axis)
            aside[axis] = _mm_sub_ps(aside[axis], _mm_mul_ps(dir[axis], at));

        const __m128 touched = _mm_cmple_ps(dot(aside, aside), square_reach);
        for (u32 lanes = u32(_mm_movemask_ps(touched)); lanes; lanes &= lanes - 1)
        {
            const Shape& shape = m_shapes[block * AT_ONCE + std::countr_zero(lanes)];
            float range = ray.range;
            if (!shape.ray(ray.start, ray.dir, range, ray.flags & CDB::OPT_CULL))
                continue;
            met = true;
            found.append_result(owner, range, shape.elem_id, ray.flags & CDB::OPT_ONLYNEAREST);
            if (ray.flags & CDB::OPT_ONLYFIRST)
                return true;
        }
    }
    return met;
}
