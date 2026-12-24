#include "stdafx.h"
#include "IGame_Level.h"
#include "xr_collide_form.h"
#include "xr_object.h"
#include "xrCDB/xr_area.h"
#include "Common/LevelStructure.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCDB/Frustum.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Threading/ScopeLock.hpp"

#ifdef DEBUG
IC float DET(const Fmatrix& a)
{
    return ((a._11 * (a._22 * a._33 - a._23 * a._32) - a._12 * (a._21 * a._33 - a._23 * a._31) +
        a._13 * (a._21 * a._32 - a._22 * a._31)));
}
#include "ObjectDump.h"
#endif

using namespace collide;

bool CCF_Skeleton::_ElementNormal(u16 elem_id, const Fvector& point, Fvector& normal)
{
    ScopeLock lock(&m_lock);
    const SkeletonCollider::Shape* shape = m_shapes.find(elem_id);
    if (!shape || !shape->valid())
        return false;
    normal = shape->normal(point);
    const float length = normal.magnitude();
    if (length <= EPS_S)
        return false;
    normal.mul(1.f / length);
    return true;
}

Fvector shape_normal(const IGameObject& object, u16 element, const Fvector& point, const Fvector& way)
{
    Fvector normal;
    CCF_Skeleton* form = smart_cast<CCF_Skeleton*>(object.GetCForm());
    if (!form || !form->_ElementNormal(element, point, normal))
        normal.invert(way);
    return normal;
}

namespace
{
u32 g_cform_reported_frame = 0;
u32 g_cform_hits = 0;

void cform_report(const char* where, IGameObject* owner)
{
    ++g_cform_hits;
    if (Device.dwFrame - g_cform_reported_frame < 600 && g_cform_hits > 1)
        return;

    g_cform_reported_frame = Device.dwFrame;
    Msg("! Skeleton cform (%s): object [%s] visual [%s] yields no kinematics - request refused (total %u)",
        where, owner ? owner->cName().c_str() : "no object",
        owner ? owner->cNameVisual().c_str() : "no visual", g_cform_hits);
}

// What a form was made for: a frame while its world is simulated, then the one pose everybody reads.
u32 pose_moment() { return Device.dwFrame << 1 | u32(poses::phase().reading() != 0); }
} // namespace

CCF_Skeleton::CCF_Skeleton(IGameObject* O) : ICollisionForm(O, cftObject)
{
    // getVisData
    IRenderVisual* pVisual = O->Visual();
    VERIFY3(PKinematics(pVisual), "Can't create skeleton without Kinematics.", O->cNameVisual().c_str());

    if (!pVisual)
    {
        cform_report("create", O);
        bv_box.invalidate();
        bv_sphere.P.set(0.f, 0.f, 0.f);
        bv_sphere.R = 0.f;
        return;
    }

    bv_box.set(pVisual->getVisData().box);
    bv_box.getsphere(bv_sphere.P, bv_sphere.R);
}

void CCF_Skeleton::BuildState(IKinematics& K)
{
    if (m_bones_stamp != K.LL_GetBonesVisibleStamp())
    {
        m_bones_stamp = K.LL_GetBonesVisibleStamp();
        m_shapes.clear();
        for (u16 i = 0; i < K.LL_BoneCount(); ++i)
        {
            if (K.LL_GetBoneVisible(i))
                m_shapes.add(i, K.LL_GetData(i).shape);
        }
    }

    const Fmatrix& L2W = owner->XFORM();
    const SkeletonCollider::Shapes& shapes = m_shapes.shapes();
    for (u32 i = 0; i < shapes.size(); ++i)
    {
        const SkeletonCollider::Shape& shape = shapes[i];
        const u16 bone = shape.elem_id;
        const Fmatrix& Mbone = K.LL_GetTransform(bone);

        VERIFY2(DET(Mbone) > EPS,
            (make_string("0 scale bone matrix, %d \n", bone) + dbg_object_full_dump_string(owner)).c_str());

        const bool was_collapsed = shape.collapsed;
        if (!m_shapes.place(i, K.LL_GetData(bone).shape, Mbone, L2W) && !was_collapsed)
        {
            Msg("! ERROR: invalid bone xform. The bone takes no hits until it is valid again.");
            Msg("! ERROR: bone_id=[%d], world_pos[%f,%f,%f]", bone, VPUSH(shape.center()));
            Msg("visual name %s", owner->cNameVisual().c_str());
            Msg("object name %s", owner->cName().c_str());
#ifdef DEBUG
            Msg(dbg_object_full_dump_string(owner).c_str());
#endif //#ifdef DEBUG
        }
    }
    m_shapes.settle();

    m_built = pose_moment();
    m_published.store(poses::phase().reading(), std::memory_order_release);
}

void CCF_Skeleton::TakeBounds()
{
    if (m_bounds_built == pose_moment())
        return;
    m_bounds_built = pose_moment();
    IRenderVisual* K = owner->Visual();
    if (!K)
    {
        cform_report("bounds", owner);
        return;
    }
    const vis_data& vis = K->getVisData();
    // The box answers how near something comes to the body, and stands off it by a hand.
    bv_box.set(vis.box);
    bv_box.grow(0.1f);
    bv_sphere = vis.sphere;
    VERIFY(_valid(bv_sphere));
}

bool CCF_Skeleton::published() const
{
    const u32 reading = poses::phase().reading();
    return reading && m_published.load(std::memory_order_acquire) == reading;
}

void CCF_Skeleton::TakePose(IKinematics& K)
{
    // What the poses are read of stands still, a bone that is hidden meanwhile too.
    const auto stale = [&] {
        if (poses::phase().reading())
            return !published();
        return m_built != pose_moment() || K.LL_GetBonesVisibleStamp() != m_bones_stamp;
    };
    if (!stale())
        return;
    TakeBounds();
    m_lock.Leave();
    K.CalculateBones();
    m_lock.Enter();
    if (stale())
        BuildState(K);
}

Fsphere CCF_Skeleton::take_sphere()
{
    ScopeLock lock(&m_lock);
    TakeBounds();
    return bv_sphere;
}

const SkeletonCollider::Shapes& CCF_Skeleton::shapes()
{
    IKinematics* K = owner->getDestroy() ? nullptr : PKinematics(owner->Visual());
    if (!K)
    {
        static const SkeletonCollider::Shapes none;
        return none;
    }
    ScopeLock lock(&m_lock);
    TakePose(*K);
    return m_shapes.shapes();
}

bool CCF_Skeleton::ray_nears_bounds(const collide::ray_defs& Q) const
{
    Fsphere sphere = bv_sphere;
    owner->XFORM().transform_tiny(sphere.P);
    float distances[2];
    int count;
    const Fsphere::ERP_Result result = sphere.intersect(Q.start, Q.dir, Q.range, count, distances);
    return result == Fsphere::rpOriginInside || (result == Fsphere::rpOriginOutside && distances[0] <= Q.range);
}

bool CCF_Skeleton::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R)
{
    // A destroyed owner can still sit in the spatial DB for a frame; the Visual() call below
    // dereferences it, so this guard has to come first.
    if (!owner || owner->getDestroy())
        return false;

    if (published())
        return ray_nears_bounds(Q) && m_shapes.ray(Q, owner, R);

    IKinematics* K = PKinematics(owner->Visual());
    if (!K)
    {
        cform_report("ray query", owner);
        return false;
    }

    {
        ScopeLock lock(&m_lock);
        TakeBounds();
        if (!ray_nears_bounds(Q))
            return false;
        TakePose(*K);
        // While the world is simulated somebody else's question may be the one to take the next pose.
        if (!published())
            return m_shapes.ray(Q, owner, R);
    }
    return m_shapes.ray(Q, owner, R);
}

//----------------------------------------------------------------------------------
CCF_EventBox::CCF_EventBox(IGameObject* O) : ICollisionForm(O, cftShape)
{
    Fvector A[8], B[8];
    A[0].set(-1, -1, -1);
    A[1].set(-1, -1, +1);
    A[2].set(-1, +1, +1);
    A[3].set(-1, +1, -1);
    A[4].set(+1, +1, +1);
    A[5].set(+1, +1, -1);
    A[6].set(+1, -1, +1);
    A[7].set(+1, -1, -1);

    const Fmatrix& T = O->XFORM();
    for (int i = 0; i < 8; i++)
    {
        A[i].mul(.5f);
        T.transform_tiny(B[i], A[i]);
    }
    bv_box.set(-.5f, -.5f, -.5f, +.5f, +.5f, +.5f);
    Fvector R;
    R.set(bv_box.vMin);
    T.transform_dir(R);
    bv_sphere.R = R.magnitude();

    Planes[0].build(B[0], B[3], B[5]);
    Planes[1].build(B[1], B[2], B[3]);
    Planes[2].build(B[6], B[5], B[4]);
    Planes[3].build(B[4], B[2], B[1]);
    Planes[4].build(B[3], B[2], B[4]);
    Planes[5].build(B[1], B[0], B[6]);
}

bool CCF_EventBox::Contact(IGameObject* O)
{
    IRenderVisual* V = O->Visual();
    vis_data& vis = V->getVisData();
    Fvector& P = vis.sphere.P;
    float R = vis.sphere.R;

    Fvector PT;
    O->XFORM().transform_tiny(PT, P);

    for (int i = 0; i < 6; i++)
    {
        if (Planes[i].classify(PT) > R)
            return false;
    }
    return true;
}
bool CCF_EventBox::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R) { return false; }
/*
void CCF_EventBox::_BoxQuery(const Fbox& B, const Fmatrix& M, u32 flags)
{ return; }
*/

//----------------------------------------------------------------------------------
//----------------------------------------------------------------------------------
//----------------------------------------------------------------------------------
CCF_Shape::CCF_Shape(IGameObject* _owner, Volume volume)
    : ICollisionForm(_owner, cftShape), m_volume(std::move(volume))
{
    if (m_volume.parts().empty())
        return;
    bv_box = m_volume.box();
    bv_sphere = m_volume.ball();
}

bool CCF_Shape::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R)
{
    const Fmatrix& place = owner->XFORM();
    const Fvector start = to_volume(Q.start);
    const Fvector direction{ Q.dir.dotproduct(place.i), Q.dir.dotproduct(place.j), Q.dir.dotproduct(place.k) };
    if (!bv_sphere.intersect(start, direction))
        return false;

    bool met = false;
    int element = 0;
    for (const Volume::Part& part : m_volume.parts())
    {
        float range = Q.range;
        bool from_within;
        if (part.meets(start, direction, range, from_within) && !(from_within && (Q.flags & CDB::OPT_CULL)))
        {
            met = true;
            R.append_result(owner, range, element, Q.flags & CDB::OPT_ONLYNEAREST);
            if (Q.flags & CDB::OPT_ONLYFIRST)
                return true;
        }
        ++element;
    }
    return met;
}

bool CCF_Shape::Contact(IGameObject* O) const
{
    Fsphere sphere;
    if (O->Visual())
    {
        O->Center(sphere.P);
        sphere.R = O->Radius();
    }
    else if (O->GetCForm())
    {
        sphere = O->GetCForm()->getSphere();
        O->XFORM().transform_tiny(sphere.P);
    }
    else
        return false;
    return touches(sphere);
}
