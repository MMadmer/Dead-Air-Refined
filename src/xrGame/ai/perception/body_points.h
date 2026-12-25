// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where on a body an eye looks: a point of the surface of its bones, a bone being the likelier the larger it is.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"
#include "xrEngine/Feel_Touch.h"

struct SBoneShape;

namespace Perception
{
struct BodyPart
{
    const SBoneShape* shape;
    u16 bone;
    float upto; // the weights of the parts up to this one, itself among them
};

// 0 for a shape that no ray meets.
float shape_weight(const SBoneShape& shape);
// On the surface of the shape, in the space of its bone.
Fvector shape_point(const SBoneShape& shape, RandomStream& random);
// The part a throw falls on. `parts` holds one at least.
const BodyPart& pick_part(const BodyPart* parts, u32 count, RandomStream& random);

// A sequence that depends on nothing but the two numbers: which thread draws from it, and when, changes nothing.
RandomStream random_of(u32 who, u32 turn);
} // namespace Perception
