#pragma once
#ifndef __XR_COLLIDE_FORM_H__
#define __XR_COLLIDE_FORM_H__

#include <atomic>

#include "SkeletonCollider.h"
#include "xrCDB/ICollisionForm.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/_obb.h"
#include "xrCore/_cylinder.h"
#include "xrCore/_sphere.h"
#include "xrCore/_plane.h"
#include "Common/math/Volume.h"

class IKinematics;

// t-defs
const u32 clGET_TRIS = (1 << 0);
const u32 clGET_BOXES = (1 << 1);
const u32 clGET_SPHERES = (1 << 2);
const u32 clQUERY_ONLYFIRST = (1 << 3); // stop if was any collision
const u32 clQUERY_TOPLEVEL = (1 << 4); // get only top level of model box/sphere
const u32 clQUERY_STATIC = (1 << 5); // static
const u32 clQUERY_DYNAMIC = (1 << 6); // dynamic
const u32 clCOARSE = (1 << 7); // coarse test (triangles vs obb)

// The shapes of the owner's bones. While the poses are only read (xrCore/Animation/PosePhase.h) they are made once, by
// whoever asks first, and every question after that reads them without a lock.
class CCF_Skeleton : public ICollisionForm
{
    SkeletonCollider m_shapes;
    u32 m_bones_stamp{}; // of the visible bones the shapes are of

    u32 m_built{}; // when the shapes were taken from the pose
    u32 m_bounds_built{}; // when the bounds were
    std::atomic<u32> m_published{}; // the reading the shapes stand still in
    Lock m_lock;

    bool published() const;
    void BuildState(IKinematics& K);
    void TakeBounds();
    // Under the form's lock, which it leaves while the pose of the moment is made: its maker may cast rays of its own.
    void TakePose(IKinematics& K);
    bool ray_nears_bounds(const collide::ray_defs& Q) const;

public:
    CCF_Skeleton(IGameObject* _owner);

    bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) override;
    // The outward normal of the bone's shape at a point of its surface.
    bool _ElementNormal(u16 elem_id, const Fvector& point, Fvector& normal);
    // The sphere around the body as it stands now, in the space of the object. Any thread may ask.
    [[nodiscard]] Fsphere take_sphere();
    // The shapes of the bones as they stand now, for the game's thread: they stay for the rest of its phase.
    const SkeletonCollider::Shapes& shapes();
};

// The outward normal of the object's shape a ray has met at a point: the way back along the ray where the form has no
// shapes of bones.
Fvector shape_normal(const IGameObject& object, u16 element, const Fvector& point, const Fvector& way);

class CCF_Shape : public ICollisionForm
{
    Volume m_volume;

public:
    CCF_Shape(IGameObject* _owner, Volume volume);

    bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) override;

    const Volume& volume() const { return m_volume; }
    // A point of the world in the space of the volume.
    Fvector to_volume(const Fvector& point) const;
    // The sphere is of the world.
    bool touches(const Fsphere& sphere) const { return m_volume.touches({ to_volume(sphere.P), sphere.R }); }
};

#endif //__XR_COLLIDE_FORM_H__
