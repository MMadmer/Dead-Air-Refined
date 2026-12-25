// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/limb_ground.h"

#include "object/GameObject.h"
#include "object/Level.h"
#include "Include/xrRender/Kinematics.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// A foot steps onto what is as high as this over its sole, and down to what is as low.
constexpr float foot_step_up = 0.5f, foot_step_down = 0.5f;
// A ray gives up after so many things a foot goes through.
constexpr int foot_passes_most = 16;

// A foot steps on no living body, and on none that was: they are left out before their collision is asked, which would
// pose them, and two that stand close would each wait for the pose of the other.
bool underfoot(const collide::ray_defs&, IGameObject* O, void*)
{
    return !static_cast<CGameObject*>(O)->cast_entity_alive();
}

bool foot_passes(const CDB::TRI& triangle)
{
    const SGameMtl* material = GMLib.GetMaterialByIdx(triangle.face.material);
    if (!material)
        return false;
    const Flags32& flags = material->Flags;
    if (flags.test(SGameMtl::flClimable))
        return true;
    return flags.test(SGameMtl::flPassable) && !flags.test(SGameMtl::flActorObstacle);
}

limbs::Contact ground_below(Fvector from, const Fvector& up, IGameObject* body)
{
    const Fvector down = Fvector().invert(up);
    float range = foot_step_up + foot_step_down;
    from.mad(up, foot_step_up);
    thread_local collide::rq_results hits;
    for (int passed = 0; passed < foot_passes_most && range > EPS_L; ++passed)
    {
        const collide::ray_defs ray(from, down, range, CDB::OPT_ONLYNEAREST | CDB::OPT_CULL, collide::rqtBoth);
        if (!Level().ObjectSpace.RayQuery(hits, ray, nullptr, nullptr, &underfoot, body))
            break;
        const collide::rq_result& nearest = *hits.r_begin();
        limbs::Contact ground;
        float distance = nearest.range;
        if (!nearest.O)
        {
            const CDB::TRI& triangle = Level().ObjectSpace.GetStaticTris()[nearest.element];
            const Fvector* corners = Level().ObjectSpace.GetStaticVerts();
            ground.touched = !foot_passes(triangle);
            ground.normal.mknormal(corners[triangle.verts[0]], corners[triangle.verts[1]], corners[triangle.verts[2]]);
        }
        else if (IKinematics* skeleton = PKinematics(nearest.O->Visual()))
        {
            // The shape of the bone was hit; the foot stands on its faces.
            IKinematics::pick_result face;
            if (skeleton->PickBone(nearest.O->XFORM(), face, range, from, down, u16(nearest.element)))
            {
                distance = face.dist;
                ground.touched = true;
                ground.normal = face.normal;
                ground.ground = 1u + nearest.O->ID();
                ground.ground_place = nearest.O->XFORM();
            }
        }
        if (ground.touched)
        {
            ground.point.mad(from, down, distance);
            if (ground.normal.dotproduct(up) < 0.f)
                ground.normal.invert();
            return ground;
        }
        from.mad(down, distance + EPS_L);
        range -= distance + EPS_L;
    }
    return {};
}
} // namespace

const limbs::Contact& limb_ground::under(const limbs::Footing& foot, const Fvector& up, CGameObject& body)
{
    const Fvector points[] = {foot.toe, foot.heel, foot.side};
    // Unless it is dug, the level does not move under a foot that stands still.
    const u32 terrain = Level().ObjectSpace.GetStaticModel()->terrain_serial();
    const auto same = [](const Fvector& a, const Fvector& b) { return a.similar(b); };
    if (!m_contact.ground && m_terrain == terrain && m_up.similar(up) &&
        std::equal(std::begin(points), std::end(points), m_asked, same))
        return m_contact;
    std::copy(std::begin(points), std::end(points), m_asked);
    m_up = up;
    m_terrain = terrain;
    m_contact = limbs::under_sole(ground_below(foot.toe, up, &body), ground_below(foot.heel, up, &body),
        ground_below(foot.side, up, &body), up);
    return m_contact;
}
