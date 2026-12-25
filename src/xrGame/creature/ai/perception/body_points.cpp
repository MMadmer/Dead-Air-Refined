// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/perception/body_points.h"

#include "xrCore/Animation/Bone.hpp"

#include <algorithm>

namespace Perception
{
float shape_weight(const SBoneShape& shape)
{
    if (shape.flags.is(SBoneShape::sfNoPickable))
        return 0.f;

    switch (shape.type)
    {
    case SBoneShape::stBox:
    {
        // A quarter of the surface: how much of a look goes to the trunk and how much to the head and the limbs was
        // tuned with it.
        const Fvector& half = shape.box.m_halfsize;
        return 2.f * (half.x * (half.y + half.z) + half.y * half.z);
    }
    case SBoneShape::stSphere: return 4.f * PI * _sqr(shape.sphere.R);
    case SBoneShape::stCylinder:
        return 2.f * PI * shape.cylinder.m_radius * (shape.cylinder.m_radius + shape.cylinder.m_height);
    default: return 0.f;
    }
}

Fvector shape_point(const SBoneShape& shape, RandomStream& random)
{
    Fvector result{};
    switch (shape.type)
    {
    case SBoneShape::stBox:
    {
        // A throw at a side of the box, drawn onto the ellipsoid the box holds: its corners are empty on a body.
        const int side = random.randI(6);
        Fvector at{side & 1 ? -1.f : 1.f, random.randF(-1.f, 1.f), random.randF(-1.f, 1.f)};
        at.normalize();
        const int axis = side / 2;
        Fvector unit;
        unit[axis] = at.x;
        unit[(axis + 1) % 3] = at.y;
        unit[(axis + 2) % 3] = at.z;

        Fmatrix box;
        shape.box.xform_full(box);
        box.transform_tiny(result, unit);
        break;
    }
    case SBoneShape::stSphere: result.random_dir(random).mul(shape.sphere.R).add(shape.sphere.P); break;
    case SBoneShape::stCylinder:
    {
        const Fcylinder& cylinder = shape.cylinder;
        Fvector up, right, ahead;
        up.normalize_safe(cylinder.m_direction);
        Fvector::generate_orthonormal_basis(up, ahead, right);

        // The side against the two ends, as their surfaces are.
        float height, radius;
        const float share = random.randF(cylinder.m_height + cylinder.m_radius);
        if (share < cylinder.m_height)
        {
            height = share - cylinder.m_height * .5f;
            radius = cylinder.m_radius;
        }
        else
        {
            height = random.randI(2) ? cylinder.m_height * .5f : -cylinder.m_height * .5f;
            radius = cylinder.m_radius * _sqrt(random.randF());
        }
        const float angle = random.randF(PI_MUL_2);
        result.mad(cylinder.m_center, up, height);
        result.mad(right, radius * _cos(angle));
        result.mad(ahead, radius * _sin(angle));
        break;
    }
    default: break;
    }
    return result;
}

const BodyPart& pick_part(const BodyPart* parts, u32 count, RandomStream& random)
{
    const float at = random.randF(parts[count - 1].upto);
    const BodyPart* found = std::lower_bound(
        parts, parts + count - 1, at, [](const BodyPart& part, float value) { return part.upto < value; });
    return *found;
}

RandomStream random_of(u32 who, u32 turn)
{
    // Neighbours in who or turn have to be torn apart before they seed the stream: its first number follows the seed.
    u64 seed = (u64(who) << 32 | turn) + 0x9e3779b97f4a7c15ull;
    seed = (seed ^ seed >> 30) * 0xbf58476d1ce4e5b9ull;
    seed = (seed ^ seed >> 27) * 0x94d049bb133111ebull;
    return RandomStream(seed ^ seed >> 31);
}
} // namespace Perception
