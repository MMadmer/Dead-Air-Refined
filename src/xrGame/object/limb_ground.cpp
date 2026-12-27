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
// The ground is told again for a foot that has gone so far aside, or up or down, and after so many seconds in any case: a
// lift may have come under it, a door may have closed.
constexpr float foot_same_height = 0.2f;
constexpr float foot_same_lean = 0.9995f;
constexpr float foot_asks_level = 0.4f, foot_asks_level_more = 0.2f, foot_asks_object = 0.15f;

float same_place(const limb_ground::Asks asks, const limbs::Footing& foot)
{
    switch (asks)
    {
    case limb_ground::Asks::Passes: return 0.15f;
    case limb_ground::Asks::Foresees: return 0.12f;
    default: return std::max(0.02f, 0.2f * foot.toe.distance_to(foot.heel));
    }
}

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

bool limb_ground::serves(const limbs::Footing& foot, const Fvector& up, const Asks asks) const
{
    if (!m_told || (m_rays == Asks::Passes && asks != Asks::Passes) || Device.fTimeGlobal > m_until ||
        m_terrain != Level().ObjectSpace.GetStaticModel()->terrain_serial() || m_up.dotproduct(up) < foot_same_lean)
        return false;
    const float same = same_place(asks, foot);
    const Fvector points[] = {foot.toe, foot.heel, foot.side};
    for (size_t i = 0; i < (m_rays == Asks::Passes ? 1 : std::size(points)); ++i)
    {
        const Fvector moved = Fvector().sub(points[i], m_asked[i]);
        const float height = moved.dotproduct(up);
        if (_abs(height) > foot_same_height || moved.square_magnitude() - height * height > same * same)
            return false;
    }
    return true;
}

// False when the object the answer is about is gone.
bool limb_ground::follow_object()
{
    if (!m_contact.ground)
        return true;
    const IGameObject* const object = Level().Objects.net_Find(u16(m_contact.ground - 1));
    if (!object)
        return false;
    m_contact.carry(object->XFORM());
    return true;
}

const limbs::Contact& limb_ground::under(const limbs::Footing& foot, const Fvector& up, CGameObject& body, const Asks asks,
    const limb_ground* const foreseen)
{
    if (serves(foot, up, asks) && follow_object())
        return m_contact;
    if (foreseen && foreseen->serves(foot, up, asks))
    {
        *this = *foreseen;
        if (follow_object())
            return m_contact;
    }

    m_told = true;
    m_rays = asks;
    m_asked[0] = foot.toe;
    m_asked[1] = foot.heel;
    m_asked[2] = foot.side;
    m_up = up;
    m_terrain = Level().ObjectSpace.GetStaticModel()->terrain_serial();
    m_contact = ground_below(foot.toe, up, &body);
    if (asks != Asks::Passes)
    {
        m_contact = limbs::under_sole(
            m_contact, ground_below(foot.heel, up, &body), ground_below(foot.side, up, &body), up);
    }
    // Those who stand in one place do not all ask in the same frame.
    const float share = _abs(foot.toe.x * 7.f - floorf(foot.toe.x * 7.f));
    m_until = Device.fTimeGlobal + (m_contact.ground ? foot_asks_object : foot_asks_level + foot_asks_level_more * share);
    return m_contact;
}
