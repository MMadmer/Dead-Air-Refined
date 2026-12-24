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

namespace
{
u32 spatial_type(rq_target tgt)
{
    return STYPE_COLLIDEABLE | (tgt & rqtObstacle ? STYPE_OBSTACLE : 0) | (tgt & rqtShape ? STYPE_SHAPE : 0);
}

// The form of the thing when it is one the ray asks for.
// An object stays in the spatial base with its destroy flag set until net_Destroy runs at the
// end of the frame, and net_Destroy frees the collision form. Queries that find the object in
// that window used to touch the freed form and crash, so they skip it instead.
ICollisionForm* asked_form(ISpatial& thing, rq_target tgt, const IGameObject* ignore_object)
{
    IGameObject* object = thing.dcast_GameObject();
    if (!object || object == ignore_object || object->getDestroy())
        return nullptr;
    ICollisionForm* form = object->GetCForm();
    if (!form)
        return nullptr;
    const u32 kind = form->Type() == cftObject ? rqtObject | rqtObstacle : rqtShape;
    return tgt & kind ? form : nullptr;
}

// A form poses its skeleton as a ray asks it, and the feet of that skeleton cast rays of their own. A ray met while
// another is under way on its thread works in other lists, and gives the outer one back its own.
class RayLists
{
    struct Lists
    {
        collide::rq_results found;
        xr_vector<ISpatial*> things;
        xr_vector<SpatialIndex::Met> met;
    };
    thread_local static xr_vector<Lists> t_outer;
    thread_local static size_t t_depth;

    collide::rq_results& m_found;
    xr_vector<ISpatial*>& m_things;

    void exchange()
    {
        Lists& outer = t_outer[t_depth - 1];
        std::swap(m_found, outer.found);
        m_things.swap(outer.things);
        t_met.swap(outer.met);
    }

public:
    // The things in the order the ray comes to them.
    thread_local static xr_vector<SpatialIndex::Met> t_met;

    RayLists(collide::rq_results& found, xr_vector<ISpatial*>& things) : m_found(found), m_things(things)
    {
        if (t_outer.size() < t_depth)
            t_outer.resize(t_depth);
        if (t_depth)
            exchange();
        ++t_depth;
    }
    ~RayLists()
    {
        m_things.clear();
        t_met.clear();
        if (--t_depth)
            exchange();
    }
};

thread_local xr_vector<RayLists::Lists> RayLists::t_outer;
thread_local size_t RayLists::t_depth;
thread_local xr_vector<SpatialIndex::Met> RayLists::t_met;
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
        SpatialSpace->q_ray(r_spatial, spatial_type(tgt), start, dir, range);
        for (ISpatial* spatial : r_spatial)
        {
            ICollisionForm* form = asked_form(*spatial, tgt, ignore_object);
            if (form && form->_RayQuery(Q, r_temp))
                return true;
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
                    return true;
            }

            // 2. Polygon doesn't pick - real database query
            xrc.ray_query(CDB::OPT_ONLYFIRST, &Static, start, dir, range);
            if (0 == xrc.r_count())
            {
                cache->set(start, dir, range, false);
                return false;
            }
            else
            {
                // cache polygon
                cache->set(start, dir, range, true);
                CDB::RESULT* R = xrc.r_begin();
                CDB::TRI& T = Static.get_tris()[R->id];
                Fvector* V = Static.get_verts();
                cache->verts[0].set(V[T.verts[0]]);
                cache->verts[1].set(V[T.verts[1]]);
                cache->verts[2].set(V[T.verts[2]]);
                return true;
            }
        }
        else
        {
            xrc.ray_query(CDB::OPT_ONLYFIRST, &Static, start, dir, range);
            return !!xrc.r_count();
        }
    }
    return false;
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
    R.set(nullptr, range, -1);
    const collide::ray_defs Q(start, dir, range, CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, tgt);
    if (tgt & rqtStatic)
    {
        xrc.ray_query(Q.flags, &Static, start, dir, range);
        if (xrc.r_count())
            R.set_if_less(xrc.r_begin());
    }
    if (tgt & rqtDyn)
        PickObject(Q, R, nullptr, nullptr, ignore_object);
    return (R.element >= 0);
}

// Changes `nearest` to the hit of an object that is nearer. The objects are asked in the order the ray comes to them: one
// behind what is met already is told by its bounds, and its skeleton is not posed for it.
void CObjectSpace::PickObject(const collide::ray_defs& ray, rq_result& nearest, collide::test_callback* tb, void* user_data,
    IGameObject* ignore_object)
{
    collide::ray_defs Q = ray;
    SpatialSpace->q_ray(RayLists::t_met, spatial_type(Q.tgt), Q.start, Q.dir, nearest.range);
#ifdef DEBUG
    if (bDebug())
        (*m_pRender)->dbgReserveSphere(RayLists::t_met.size());
#endif
    for (const SpatialIndex::Met& met : RayLists::t_met)
    {
        ICollisionForm* form = asked_form(*met.thing, Q.tgt, ignore_object);
        if (!form || (tb && !tb(ray, form->Owner(), user_data)))
            continue;
        Q.range = nearest.range;
        r_temp.r_clear();
        const bool hit = form->_RayQuery(Q, r_temp);
        if (hit)
            nearest.set_if_less(r_temp.r_begin());
#ifdef DEBUG
        if (bDebug())
            (*m_pRender)->dbgAddSphere(met.thing->GetSpatialData().sphere, hit ? color_xrgb(128, 128, 196) : color_xrgb(64, 64, 64));
#endif
    }
}

//--------------------------------------------------------------------------------
// RayQuery
//--------------------------------------------------------------------------------
bool CObjectSpace::RayQuery(collide::rq_results& dest, const collide::ray_defs& R, collide::rq_callback* CB,
    void* user_data, collide::test_callback* tb, IGameObject* ignore_object)
{
    const RayLists lists(r_temp, r_spatial);
    return _RayQuery(dest, R, CB, user_data, tb, ignore_object);
}
bool CObjectSpace::_RayQuery(collide::rq_results& r_dest, const collide::ray_defs& R, collide::rq_callback* CB,
    void* user_data, collide::test_callback* tb, IGameObject* ignore_object)
{
    r_dest.r_clear();
    const bool with_level = R.tgt & rqtStatic, with_objects = R.tgt & rqtDyn;
    if (with_level)
        xrc.ray_query(R.flags, &Static, R.start, R.dir, R.range);

    if (R.flags & CDB::OPT_ONLYNEAREST)
    {
        rq_result nearest;
        nearest.set(nullptr, R.range, -1);
        if (with_level && xrc.r_count())
            nearest.set(nullptr, xrc.r_begin()->range, xrc.r_begin()->id);
        if (with_objects)
            PickObject(R, nearest, tb, user_data, ignore_object);
        if (!nearest.valid())
            return false;
        r_dest.append_result(nearest);
        if (CB)
            CB(nearest, user_data);
        return true;
    }

    r_temp.r_clear();
    if (with_level)
    {
        for (const CDB::RESULT& hit : *xrc.r_get())
            r_temp.append_result(rq_result().set(nullptr, hit.range, hit.id));
    }
    if (with_objects)
    {
        SpatialSpace->q_ray(r_spatial, spatial_type(R.tgt), R.start, R.dir, R.range);
        for (ISpatial* spatial : r_spatial)
        {
            ICollisionForm* form = asked_form(*spatial, R.tgt, ignore_object);
            if (form && !(tb && !tb(R, form->Owner(), user_data)))
                form->_RayQuery(R, r_temp);
        }
    }
    r_temp.r_sort();
    for (rq_result& hit : *r_temp.r_get())
    {
        r_dest.append_result(hit);
        if ((CB && !CB(hit, user_data)) || (R.flags & CDB::OPT_ONLYFIRST))
            break;
    }
    return r_dest.r_count();
}

bool CObjectSpace::RayQuery(collide::rq_results& r_dest, ICollisionForm* target, const collide::ray_defs& R)
{
    VERIFY(target);
    r_dest.r_clear();
    return target->_RayQuery(R, r_dest);
}
