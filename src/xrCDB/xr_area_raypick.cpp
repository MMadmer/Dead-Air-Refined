#include "stdafx.h"
#include "xr_area.h"
#include "ISpatial.h"
#include "xrEngine/xr_collide_form.h"
#include "xrEngine/xr_object.h"
#include "Intersect.hpp"

#ifdef DEBUG
static bool _cdb_bDebug = false;
extern bool* cdb_bDebug = &_cdb_bDebug;
bool bDebug() { return *cdb_bDebug; }
#endif
using namespace collide;

// An object stays in the spatial base with its destroy flag set until net_Destroy runs at the
// end of the frame, and net_Destroy frees the collision form. Queries that find the object in
// that window used to touch the freed form and crash, so they skip it instead.
IC ICollisionForm* query_cform(IGameObject* collidable)
{
    if (!collidable || collidable->getDestroy())
        return nullptr;

    return collidable->GetCForm();
}

namespace
{
// A form poses its skeleton as a ray asks it, and the feet of that skeleton cast rays of their own. A ray met while
// another is under way on its thread works in other lists, and gives the outer one back its own.
class RayLists
{
    struct Lists
    {
        collide::rq_results found;
        xr_vector<ISpatial*> met;
    };
    thread_local static xr_vector<Lists> t_outer;
    thread_local static size_t t_depth;

    collide::rq_results& m_found;
    xr_vector<ISpatial*>& m_met;

    void exchange()
    {
        std::swap(m_found, t_outer[t_depth - 1].found);
        m_met.swap(t_outer[t_depth - 1].met);
    }

public:
    RayLists(collide::rq_results& found, xr_vector<ISpatial*>& met) : m_found(found), m_met(met)
    {
        if (t_outer.size() < t_depth)
            t_outer.resize(t_depth);
        if (t_depth)
            exchange();
        ++t_depth;
    }
    ~RayLists()
    {
        m_met.clear();
        if (--t_depth)
            exchange();
    }
};

thread_local xr_vector<RayLists::Lists> RayLists::t_outer;
thread_local size_t RayLists::t_depth;
} // namespace

//--------------------------------------------------------------------------------
// RayTest - Occluded/No
//--------------------------------------------------------------------------------
bool CObjectSpace::RayTest(const Fvector& start, const Fvector& dir, float range, collide::rq_target tgt,
    collide::ray_cache* cache, IGameObject* ignore_object)
{
    const RayLists lists(r_temp, r_spatial);
    return _RayTest(start, dir, range, tgt, cache, ignore_object);
}
bool CObjectSpace::_RayTest(const Fvector& start, const Fvector& dir, float range, collide::rq_target tgt,
    collide::ray_cache* cache, IGameObject* ignore_object)
{
    VERIFY(_abs(dir.magnitude() - 1) < EPS);
    r_temp.r_clear();

    collide::ray_defs Q(start, dir, range, CDB::OPT_ONLYFIRST, tgt);

    // dynamic test
    if (tgt & rqtDyn)
    {
        u32 d_flags =
            STYPE_COLLIDEABLE | ((tgt & rqtObstacle) ? STYPE_OBSTACLE : 0) | ((tgt & rqtShape) ? STYPE_SHAPE : 0);
        // traverse object database
        SpatialSpace->q_ray(r_spatial, d_flags, start, dir, range);
        // Determine visibility for dynamic part of scene
        for (auto spatial : r_spatial)
        {
            IGameObject* collidable = spatial->dcast_GameObject();
            if (collidable && (collidable != ignore_object))
            {
                ICollisionForm* cform = query_cform(collidable);
                if (!cform)
                    continue;
                ECollisionFormType tp = cform->Type();
                if ((tgt & (rqtObject | rqtObstacle)) && (tp == cftObject) && cform->_RayQuery(Q, r_temp))
                    return TRUE;
                if ((tgt & rqtShape) && (tp == cftShape) && cform->_RayQuery(Q, r_temp))
                    return TRUE;
            }
        }
    }
    // static test
    if (tgt & rqtStatic)
    {
        // If we get here - test static model
        if (cache)
        {
            cache->follow(Static);
            // 0. similar query???
            if (cache->similar(start, dir, range))
            {
                return cache->result;
            }

            // 1. Check cached polygon
            float _u, _v, _range;
            if (CDB::TestRayTri(start, dir, cache->verts, _u, _v, _range, false))
            {
                if (_range > 0 && _range < range)
                    return TRUE;
            }

            // 2. Polygon doesn't pick - real database query
            xrc.ray_query(CDB::OPT_ONLYFIRST, &Static, start, dir, range);
            if (0 == xrc.r_count())
            {
                cache->set(start, dir, range, FALSE);
                return FALSE;
            }
            else
            {
                // cache polygon
                cache->set(start, dir, range, TRUE);
                CDB::RESULT* R = xrc.r_begin();
                CDB::TRI& T = Static.get_tris()[R->id];
                Fvector* V = Static.get_verts();
                cache->verts[0].set(V[T.verts[0]]);
                cache->verts[1].set(V[T.verts[1]]);
                cache->verts[2].set(V[T.verts[2]]);
                return TRUE;
            }
        }
        else
        {
            xrc.ray_query(CDB::OPT_ONLYFIRST, &Static, start, dir, range);
            return !!xrc.r_count();
        }
    }
    return FALSE;
}

//--------------------------------------------------------------------------------
// RayPick
//--------------------------------------------------------------------------------
bool CObjectSpace::RayPick(
    const Fvector& start, const Fvector& dir, float range, rq_target tgt, rq_result& R, IGameObject* ignore_object)
{
    const RayLists lists(r_temp, r_spatial);
    return _RayPick(start, dir, range, tgt, R, ignore_object);
}
bool CObjectSpace::_RayPick(
    const Fvector& start, const Fvector& dir, float range, rq_target tgt, rq_result& R, IGameObject* ignore_object)
{
    r_temp.r_clear();
    R.O = nullptr;
    R.range = range;
    R.element = -1;
    // static test
    if (tgt & rqtStatic)
    {
        xrc.ray_query(CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, &Static, start, dir, range);
        if (xrc.r_count())
            R.set_if_less(xrc.r_begin());
    }
    // dynamic test
    if (tgt & rqtDyn)
    {
        collide::ray_defs Q(start, dir, R.range, CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, tgt);
        // traverse object database
        u32 d_flags =
            STYPE_COLLIDEABLE | ((tgt & rqtObstacle) ? STYPE_OBSTACLE : 0) | ((tgt & rqtShape) ? STYPE_SHAPE : 0);
        SpatialSpace->q_ray(r_spatial, d_flags, start, dir, R.range);
        // Determine visibility for dynamic part of scene
#ifdef DEBUG
        if (bDebug())
            (*m_pRender)->dbgReserveSphere(r_spatial.size());
#endif
        for (auto* spatial : r_spatial)
        {
            IGameObject* collidable = spatial->dcast_GameObject();
            if (!collidable)
                continue;
            if (collidable == ignore_object)
                continue;
            ICollisionForm* pick_cform = query_cform(collidable);
            if (!pick_cform)
                continue;
            ECollisionFormType tp = pick_cform->Type();
            if (((tgt & (rqtObject | rqtObstacle)) && (tp == cftObject)) || ((tgt & rqtShape) && (tp == cftShape)))
            {
                u32 C = color_xrgb(64, 64, 64);
                Q.range = R.range;
                if (pick_cform->_RayQuery(Q, r_temp))
                {
                    C = color_xrgb(128, 128, 196);
                    R.set_if_less(r_temp.r_begin());
                }
#ifdef DEBUG
                if (bDebug())
                {
                    Fsphere S;
                    S.P = spatial->GetSpatialData().sphere.P;
                    S.R = spatial->GetSpatialData().sphere.R;
                    (*m_pRender)->dbgAddSphere(S, C);
                }
#endif
            }
        }
    }
    return (R.element >= 0);
}

//--------------------------------------------------------------------------------
// RayQuery
//--------------------------------------------------------------------------------
bool CObjectSpace::RayQuery(collide::rq_results& dest, const collide::ray_defs& R, collide::rq_callback* CB,
    LPVOID user_data, collide::test_callback* tb, IGameObject* ignore_object)
{
    const RayLists lists(r_temp, r_spatial);
    return _RayQuery(dest, R, CB, user_data, tb, ignore_object);
}
bool CObjectSpace::_RayQuery(collide::rq_results& r_dest, const collide::ray_defs& R, collide::rq_callback* CB,
    LPVOID user_data, collide::test_callback* tb, IGameObject* ignore_object)
{
    // initialize query
    r_dest.r_clear();
    r_temp.r_clear();

    rq_target s_mask = rqtStatic;
    rq_target d_mask = rq_target(((R.tgt & rqtObject) ? rqtObject : rqtNone) |
        ((R.tgt & rqtObstacle) ? rqtObstacle : rqtNone) | ((R.tgt & rqtShape) ? rqtShape : rqtNone));
    u32 d_flags =
        STYPE_COLLIDEABLE | ((R.tgt & rqtObstacle) ? STYPE_OBSTACLE : 0) | ((R.tgt & rqtShape) ? STYPE_SHAPE : 0);

    // Test static
    if (R.tgt & s_mask)
    {
        xrc.ray_query(R.flags, &Static, R.start, R.dir, R.range);

        for(auto &i : *xrc.r_get())
            r_temp.append_result(rq_result().set(nullptr, i.range, i.id));
    }
    // Test dynamic
    if (R.tgt & d_mask)
    {
        // Traverse object database. Of the nearest hit alone nothing behind the wall can be.
        const float reach = (R.flags & CDB::OPT_ONLYNEAREST) && r_temp.r_count() ? r_temp.r_begin()->range : R.range;
        SpatialSpace->q_ray(r_spatial, d_flags, R.start, R.dir, reach);
        for (auto& p_spatial : r_spatial)
        {
            IGameObject* collidable = p_spatial->dcast_GameObject();
            if (!collidable)
                continue;
            if (collidable == ignore_object)
                continue;
            ICollisionForm* cform = query_cform(collidable);
            if (!cform)
                continue;
            ECollisionFormType tp = cform->Type();
            if (((R.tgt & (rqtObject | rqtObstacle)) && (tp == cftObject)) || ((R.tgt & rqtShape) && (tp == cftShape)))
            {
                if (tb && !tb(R, collidable, user_data))
                    continue;
                cform->_RayQuery(R, r_temp);
            }
        }
    }
    if (r_temp.r_count())
    {
        r_temp.r_sort();
        for(auto &i : *r_temp.r_get())
        {
            r_dest.append_result(i);
            if (!(CB ? CB(i, user_data) : TRUE))
                return r_dest.r_count();
            if (R.flags & (CDB::OPT_ONLYNEAREST | CDB::OPT_ONLYFIRST))
                return r_dest.r_count();
        }
    }
    return r_dest.r_count();
}

bool CObjectSpace::RayQuery(collide::rq_results& r_dest, ICollisionForm* target, const collide::ray_defs& R)
{
    VERIFY(target);
    r_dest.r_clear();
    return target->_RayQuery(R, r_dest);
}
