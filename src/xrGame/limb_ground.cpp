// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "limb_ground.h"

#include "GameObject.h"
#include "Level.h"
#include "Include/xrRender/Kinematics.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
// A foot steps onto what is as high as this over its sole, and down to what is as low.
constexpr float foot_step_up = 0.5f, foot_step_down = 0.5f;
// Hits farther from each other than this many lengths of the foot lie on different steps.
constexpr float foot_one_plane = 1.5f;
// A ray gives up after so many things a foot goes through.
constexpr int foot_passes_most = 16;

struct ground_hit
{
    bool found{};
    Fvector point{}, normal{};
    CGameObject* object{};
};

// A foot steps on no living body, and on none that was: they are left out before their collision is asked, which would
// pose them, and two that stand close would each wait for the pose of the other.
bool underfoot(const collide::ray_defs&, IGameObject* O, void*)
{
    return !static_cast<CGameObject*>(O)->cast_entity_alive();
}

bool foot_passes(const CDB::TRI& triangle)
{
    const SGameMtl* material = GMLib.GetMaterialByIdx(triangle.material);
    if (!material)
        return false;
    const Flags32& flags = material->Flags;
    if (flags.test(SGameMtl::flClimable))
        return true;
    return flags.test(SGameMtl::flPassable) && !flags.test(SGameMtl::flActorObstacle);
}

ground_hit ground_below(Fvector from, const Fvector& up, IGameObject* body)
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
        ground_hit hit;
        float distance = nearest.range;
        if (!nearest.O)
        {
            const CDB::TRI& triangle = Level().ObjectSpace.GetStaticTris()[nearest.element];
            const Fvector* corners = Level().ObjectSpace.GetStaticVerts();
            hit.found = !foot_passes(triangle);
            hit.normal.mknormal(corners[triangle.verts[0]], corners[triangle.verts[1]], corners[triangle.verts[2]]);
        }
        else if (IKinematics* skeleton = PKinematics(nearest.O->Visual()))
        {
            // The shape of the bone was hit; the foot stands on its faces.
            IKinematics::pick_result face;
            hit.found = skeleton->PickBone(nearest.O->XFORM(), face, range, from, down, u16(nearest.element));
            if (hit.found)
            {
                distance = face.dist;
                hit.normal = face.normal;
                hit.object = static_cast<CGameObject*>(nearest.O);
            }
        }
        if (hit.found)
        {
            hit.point.mad(from, down, distance);
            if (hit.normal.dotproduct(up) < 0.f)
                hit.normal.invert();
            return hit;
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

    ground_hit hits[3];
    const ground_hit* highest = nullptr;
    for (int i = 0; i < 3; ++i)
    {
        hits[i] = ground_below(points[i], up, &body);
        if (hits[i].found && (!highest || hits[i].point.dotproduct(up) > highest->point.dotproduct(up)))
            highest = &hits[i];
    }
    m_contact = {};
    if (!highest)
        return m_contact;
    m_contact.touched = true;
    m_contact.point = highest->point;
    m_contact.normal = highest->normal;
    if (highest->object)
    {
        m_contact.ground = 1u + highest->object->ID();
        m_contact.ground_place = highest->object->XFORM();
    }

    const float one_plane = foot_one_plane * foot.toe.distance_to(foot.heel);
    if (!hits[0].found || !hits[1].found || !hits[2].found || hits[0].point.distance_to(hits[1].point) > one_plane ||
        hits[0].point.distance_to(hits[2].point) > one_plane)
        return m_contact;
    Fvector normal;
    normal.crossproduct(Fvector().sub(hits[1].point, hits[0].point), Fvector().sub(hits[2].point, hits[0].point));
    if (const float area = normal.magnitude(); area > EPS)
    {
        normal.mul((normal.dotproduct(up) < 0.f ? -1.f : 1.f) / area);
        m_contact.normal = normal;
        m_contact.point = hits[0].point;
    }
    return m_contact;
}
