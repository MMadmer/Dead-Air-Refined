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
#include "xrCore/Threading/Lock.hpp"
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

namespace
{
// One skeleton is ray-queried from several threads at once - the actor's own rays on the main
// thread, the visibility and object-handler tasks of the parallel frame sequence - and the first
// to find the frame stale rebuilt the element list while the others walked it, or rebuilt it as
// well: two threads growing one vector. Striped by form, so unrelated skeletons never wait for
// each other; file-scope because the class is exported with its implicit copy operations.
Lock g_cform_locks[64];
Lock& cform_lock(const void* form) { return g_cform_locks[(reinterpret_cast<uintptr_t>(form) >> 6) & 63]; }
} // namespace

void CCF_Skeleton::SElement::center(Fvector& center) const
{
    switch (type)
    {
    case SBoneShape::stBox:
        center.set(-b_IM.c.dotproduct(b_IM.i), -b_IM.c.dotproduct(b_IM.j), -b_IM.c.dotproduct(b_IM.k));
        break;
    case SBoneShape::stSphere: center.set(s_sphere.P); break;
    case SBoneShape::stCylinder: center.set(c_cylinder.m_center); break;
    default: NODEFAULT;
    }
}

void CCF_Skeleton::SElement::normal(const Fvector& point, Fvector& normal) const
{
    switch (type)
    {
    case SBoneShape::stBox:
    {
        // The face the point lies on is the one it is the least inside of.
        Fvector local;
        b_IM.transform_tiny(local, point);
        int axis = 0;
        for (int i = 1; i < 3; ++i)
        {
            if (_abs(local[i]) - b_hsize[i] > _abs(local[axis]) - b_hsize[axis])
                axis = i;
        }
        const float side = local[axis] < 0.f ? -1.f : 1.f;
        normal.set(b_IM.i[axis], b_IM.j[axis], b_IM.k[axis]).mul(side);
        break;
    }
    case SBoneShape::stSphere: normal.sub(point, s_sphere.P); break;
    case SBoneShape::stCylinder:
    {
        const Fvector& axis = c_cylinder.m_direction;
        const Fvector from_center = Fvector().sub(point, c_cylinder.m_center);
        const float height = from_center.dotproduct(axis);
        const Fvector aside = Fvector().mad(from_center, axis, -height);
        if (_abs(height) - c_cylinder.m_height * .5f > aside.magnitude() - c_cylinder.m_radius)
            normal.mul(axis, height < 0.f ? -1.f : 1.f);
        else
            normal.set(aside);
        break;
    }
    default: NODEFAULT;
    }
}

const CCF_Skeleton::SElement* CCF_Skeleton::FindElement(u16 elem_id) const
{
    const auto it = std::lower_bound(elements.begin(), elements.end(), elem_id, [](const SElement& E, u16 elem)
    {
        return E.elem_id < elem;
    });
    return it != elements.end() && it->elem_id == elem_id ? &*it : nullptr;
}

bool CCF_Skeleton::_ElementNormal(u16 elem_id, const Fvector& point, Fvector& normal)
{
    ScopeLock lock{ &cform_lock(this) };
    const SElement* element = FindElement(elem_id);
    if (!element || !element->valid())
        return false;
    element->normal(point, normal);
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

IC bool RAYvsOBB(const Fmatrix& IM, const Fvector& b_hsize, const Fvector& S, const Fvector& D, float& R, bool bCull)
{
    Fbox E = {-b_hsize.x, -b_hsize.y, -b_hsize.z, b_hsize.x, b_hsize.y, b_hsize.z};
    // XForm world-2-local
    Fvector SL, DL, PL;
    IM.transform_tiny(SL, S);
    IM.transform_dir(DL, D);

    // Actual test
    Fbox::ERP_Result rp_res = E.Pick2(SL, DL, PL);
    if ((rp_res == Fbox::rpOriginOutside) || (!bCull && (rp_res == Fbox::rpOriginInside)))
    {
        float d = PL.distance_to_sqr(SL);
        if (d < R * R)
        {
            R = _sqrt(d);
            VERIFY(R >= 0.f);
            return true;
        }
    }
    return false;
}
IC bool RAYvsSPHERE(const Fsphere& s_sphere, const Fvector& S, const Fvector& D, float& R, bool bCull)
{
    Fsphere::ERP_Result rp_res = s_sphere.intersect(S, D, R);
    VERIFY(R >= 0.f);
    return ((rp_res == Fsphere::rpOriginOutside) || (!bCull && (rp_res == Fsphere::rpOriginInside)));
}
IC bool RAYvsCYLINDER(const Fcylinder& c_cylinder, const Fvector& S, const Fvector& D, float& R, bool bCull)
{
    // Actual test
    Fcylinder::ERP_Result rp_res = c_cylinder.intersect(S, D, R);
    VERIFY(R >= 0.f);
    return ((rp_res == Fcylinder::rpOriginOutside) || (!bCull && (rp_res == Fcylinder::rpOriginInside)));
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

void CCF_Skeleton::BuildState()
{
    m_built = pose_moment();
    IRenderVisual* pVisual = owner->Visual();
    IKinematics* K = PKinematics(pVisual);
    if (!K)
    {
        cform_report("rebuild", owner);
        return;
    }
    const Fmatrix& L2W = owner->XFORM();

    if (vis_stamp != K->LL_GetBonesVisibleStamp())
    {
        vis_stamp = K->LL_GetBonesVisibleStamp();
        elements.clear();
        for (u16 i = 0; i < K->LL_BoneCount(); i++)
        {
            if (!K->LL_GetBoneVisible(i))
                continue;
            SBoneShape& shape = K->LL_GetData(i).shape;
            if (SBoneShape::stNone == shape.type)
                continue;
            if (shape.flags.is(SBoneShape::sfNoPickable))
                continue;
            elements.push_back(SElement(i, shape.type));
        }
    }

    for (auto I = elements.begin(); I != elements.end(); ++I)
    {
        if (I->elem_id == u16(-1) || !I->type)
            continue;
        SBoneShape& shape = K->LL_GetData(I->elem_id).shape;
        Fmatrix ME, T, TW;
        const Fmatrix& Mbone = K->LL_GetTransform(I->elem_id);

        VERIFY2(DET(Mbone) > EPS,
            (make_string("0 scale bone matrix, %d \n", I->elem_id) + dbg_object_full_dump_string(owner)).c_str());

        switch (I->type)
        {
        case SBoneShape::stBox:
        {
            const Fobb& B = shape.box;
            B.xform_get(ME);

            // VERIFY2( DET(ME)>EPS, ( make_string("0 scale bone matrix, %d \n", I->elem_id ) +
            // dbg_object_full_dump_string( owner ) ).c_str() );

            I->b_hsize.set(B.m_halfsize);
            // prepare matrix World to Element
            T.mul_43(Mbone, ME); // model space
            TW.mul_43(L2W, T); // world space
            const bool was_collapsed = I->collapsed;
            I->collapsed = !I->b_IM.invert_b(TW);
            if (I->collapsed && !was_collapsed)
            {
                Msg("! ERROR: invalid bone xform. The bone takes no hits until it is valid again.");
                Msg("! ERROR: bone_id=[%d], world_pos[%f,%f,%f]", I->elem_id, VPUSH(TW.c));
                Msg("visual name %s", owner->cNameVisual().c_str());
                Msg("object name %s", owner->cName().c_str());
#ifdef DEBUG
                Msg(dbg_object_full_dump_string(owner).c_str());
#endif //#ifdef DEBUG
            }
        }
        break;
        case SBoneShape::stSphere:
        {
            const Fsphere& S = shape.sphere;
            Mbone.transform_tiny(I->s_sphere.P, S.P);
            L2W.transform_tiny(I->s_sphere.P);
            I->s_sphere.R = S.R;
        }
        break;
        case SBoneShape::stCylinder:
        {
            const Fcylinder& C = shape.cylinder;
            auto& c_cylinder = I->c_cylinder;
            Mbone.transform_tiny(c_cylinder.m_center, C.m_center);
            L2W.transform_tiny(c_cylinder.m_center);
            Mbone.transform_dir(c_cylinder.m_direction, C.m_direction);
            L2W.transform_dir(c_cylinder.m_direction);
            c_cylinder.m_height = C.m_height;
            c_cylinder.m_radius = C.m_radius;
        }
        break;
        }
    }
}

void CCF_Skeleton::BuildTopLevel()
{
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

#ifdef DEBUG
void CCF_Skeleton::_dbg_refresh()
{
    if (IKinematics* K = PKinematics(owner->Visual()))
        K->CalculateBones();
    BuildTopLevel();
    BuildState();
}
#endif

void CCF_Skeleton::TakePose(IKinematics& K, Lock& lock)
{
    const auto stale = [&] { return m_built != pose_moment() || K.LL_GetBonesVisibleStamp() != vis_stamp; };
    if (!stale())
        return;
    lock.Leave();
    K.CalculateBones();
    lock.Enter();
    if (stale())
        BuildState();
}

Fsphere CCF_Skeleton::take_sphere()
{
    ScopeLock lock(&cform_lock(this));
    if (m_bounds_built != pose_moment())
        BuildTopLevel();
    return bv_sphere;
}

void CCF_Skeleton::take_shapes(ElementVec& to)
{
    to.clear();
    if (!owner || owner->getDestroy())
        return;
    IKinematics* K = PKinematics(owner->Visual());
    if (!K)
        return;
    Lock& lock = cform_lock(this);
    lock.Enter();
    TakePose(*K, lock);
    to.assign(elements.begin(), elements.end());
    lock.Leave();
}

bool CCF_Skeleton::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R)
{
    // A destroyed owner can still sit in the spatial DB for a frame; the Visual() call below
    // dereferences it, so this guard has to come first.
    if (!owner || owner->getDestroy())
        return false;

    IKinematics* K = PKinematics(owner->Visual());
    if (!K)
    {
        cform_report("ray query", owner);
        return false;
    }

    Lock& lock = cform_lock(this);
    lock.Enter();
    if (m_bounds_built != pose_moment())
        BuildTopLevel();

    Fsphere w_bv_sphere;
    owner->XFORM().transform_tiny(w_bv_sphere.P, bv_sphere.P);
    w_bv_sphere.R = bv_sphere.R;

    //
    float tgt_dist = Q.range;
    float aft[2];
    int quant;
    Fsphere::ERP_Result res1 = w_bv_sphere.intersect(Q.start, Q.dir, tgt_dist, quant, aft);
    if ((Fsphere::rpNone == res1) || ((Fsphere::rpOriginOutside == res1) && (aft[0] > tgt_dist)))
    {
        lock.Leave();
        return false;
    }

    TakePose(*K, lock);

    bool bHIT = false;
    for (auto I = elements.begin(); I != elements.end(); ++I)
    {
        if (!I->valid())
            continue;
        bool res = false;
        float range = Q.range;
        switch (I->type)
        {
        case SBoneShape::stBox:
            res = RAYvsOBB(I->b_IM, I->b_hsize, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);
            break;
        case SBoneShape::stSphere:
            res = RAYvsSPHERE(I->s_sphere, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);

            break;
        case SBoneShape::stCylinder:
            res = RAYvsCYLINDER(I->c_cylinder, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);
            break;
        }
        if (res)
        {
            bHIT = true;
            R.append_result(owner, range, I->elem_id, Q.flags & CDB::OPT_ONLYNEAREST);
            if (Q.flags & CDB::OPT_ONLYFIRST)
                break;
        }
    }
    lock.Leave();
    return bHIT;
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
