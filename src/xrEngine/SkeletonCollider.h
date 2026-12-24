// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/_cylinder.h"
#include "xrCore/_fbox.h"
#include "xrCore/_matrix.h"
#include "xrCore/_sphere.h"

class IGameObject;
namespace collide
{
struct ray_defs;
class rq_results;
}

// The shapes of a skeleton's bones where they stand in the world, laid out for rays. A ray looks at the box around them all,
// then at the balls around four shapes at a time, and only at the shapes whose balls it touches by themselves: those tests
// alone say what is hit and how far away.
//
// It is made by one thread, and any number of them may ask it after that.
class SkeletonCollider
{
public:
    struct Shape
    {
        union
        {
            struct
            {
                Fmatrix b_frame; // the box to the world
                Fvector b_hsize;
            };
            Fsphere s_sphere;
            Fcylinder c_cylinder;
        };
        u16 type;
        u16 elem_id; // the bone
        // The bone has no volume in this pose (an animation scaled it away): it takes no hits until it has one again.
        bool collapsed;

        Shape(u16 bone, u16 type_) : type(type_), elem_id(bone), collapsed(false) {}
        bool valid() const { return !collapsed; }
        const Fvector& center() const;
        // Along the outward normal at a point of the surface, of any length.
        Fvector normal(const Fvector& point) const;
        // Whether the ray meets the shape nearer than `range`, which becomes the distance. With `cull` a shape the ray
        // begins in is not met.
        bool ray(const Fvector& start, const Fvector& dir, float& range, bool cull) const;
    };
    using Shapes = xr_vector<Shape>;

    // The bones that take hits, in ascending order.
    void clear();
    void add(u16 bone, const SBoneShape& shape);

    // Every shape is placed, by its number in shapes(), and settle() ends that. False when the bone has no volume.
    bool place(u32 index, const SBoneShape& shape, const Fmatrix& bone, const Fmatrix& body);
    void settle();

    const Shapes& shapes() const { return m_shapes; }
    const Shape* find(u16 bone) const;

    // Adds what the ray meets to `found` as hits of the owner, by the flags of the ray: every shape, the nearest or any one.
    bool ray(const collide::ray_defs& ray, IGameObject* owner, collide::rq_results& found) const;

private:
    // The balls around four shapes. Of a shape that takes no hits and of an empty place the square is below zero.
    struct alignas(16) Balls
    {
        float at[3][4];
        float square[4]; // of the radius
    };

    bool may_meet(const Fvector& start, const Fvector& dir, float last) const;

    Shapes m_shapes;
    xr_vector<Balls> m_balls;
    Fbox m_box{};
};
