// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/surface_trace.h"

#include "player/Actor.h"
#include "object/Level.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/xr_collide_form.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "base/actor_defs.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"

namespace
{
collide::rq_results surface_results;

struct Trace
{
    SurfaceHit* hit;
    Fvector from;
    Fvector dir;
    const IGameObject* unseen;
    u32 passed; // the flag of a material that lets the ray through
};

bool on_surface(collide::rq_result& result, void* params)
{
    const Trace& trace = *static_cast<Trace*>(params);
    SurfaceHit& hit = *trace.hit;
    if (result.range >= hit.range)
        return true;

    Fvector point;
    point.mad(trace.from, trace.dir, result.range);
    if (result.O)
    {
        IKinematics* model = result.O->Visual() ? result.O->Visual()->dcast_PKinematics() : nullptr;
        if (!model || result.O == trace.unseen)
            return true;
        hit.normal = shape_normal(*result.O, u16(result.element), point, trace.dir);
        hit.material = model->LL_GetData(u16(result.element)).game_mtl_idx;
        hit.triangle = -1;
    }
    else
    {
        const CDB::TRI& triangle = Level().ObjectSpace.GetStaticTris()[result.element];
        const SGameMtl* material = GMLib.GetMaterialByIdx(triangle.face.material);
        if (!material || material->Flags.test(trace.passed))
            return true;
        const Fvector* verts = Level().ObjectSpace.GetStaticVerts();
        Fvector normal;
        normal.mknormal_non_normalized(verts[triangle.verts[0]], verts[triangle.verts[1]], verts[triangle.verts[2]]);
        if (normal.square_magnitude() < EPS_S * EPS_S)
            return true;
        normal.normalize();
        if (normal.dotproduct(trace.dir) > 0.f)
            normal.invert();
        hit.normal = normal;
        hit.material = u16(triangle.face.material);
        hit.triangle = result.element;
    }
    hit.object = result.O;
    hit.point = point;
    hit.range = result.range;
    return true;
}
} // namespace

bool trace_surface(SurfaceTrace who, const Fvector& from, const Fvector& dir, float range, const IGameObject* ignore,
    SurfaceHit& hit)
{
    hit = {};
    hit.range = range;
    Trace trace{&hit, from, dir, nullptr, SGameMtl::flActorObstacle};
    if (who == SurfaceTrace::Thing)
    {
        const CActor* actor = Actor();
        trace.unseen = actor && actor->active_cam() == eacFirstEye ? actor : nullptr;
        trace.passed = SGameMtl::flPassable;
    }
    const collide::ray_defs ray(from, dir, range, CDB::OPT_CULL, collide::rqtBoth);
    surface_results.r_clear();
    Level().ObjectSpace.RayQuery(surface_results, ray, &on_surface, &trace, nullptr, const_cast<IGameObject*>(ignore));
    return hit.range < range;
}
