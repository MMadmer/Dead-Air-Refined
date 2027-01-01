// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/da_aim_assist.h"
#include "player/Actor.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "object/Level.h"
#include "object/entity_alive.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/IGame_Persistent.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

u32 g_gamepad_aim_assist = AimAssistFull;

namespace
{
// configs\engine\aim_assist.ltx. Of a pair the first is of the full help, the second of the lesser one.
struct AimAssistData
{
    float reach, looks_every, cone, cone_at_once;
    u32 most;
    xr_vector<shared_str> bones;
    float half_width;
    Fvector2 half_width_limits;
    float always_seen, stops_short;
    Fvector2 slowest;
    float slowest_from_hip, free_beyond, free_beyond_angle;
    Fvector2 follows;
    float follows_from_hip;
    Fvector2 follows_look;
    float follows_move, follows_to;
    float snap, snap_leaves, snap_ends_at;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(looks_every, "looks_every");
        in(cone, "cone");
        in(cone_at_once, "cone_at_once");
        in(most, "most");
        in(bones, "bones");
        in(half_width, "half_width");
        in(half_width_limits, "half_width_limits", EPS, 1000.f);
        in(always_seen, "always_seen", EPS);
        in(stops_short, "stops_short");
        in(slowest, "slowest");
        in(slowest_from_hip, "slowest_from_hip");
        in(free_beyond, "free_beyond", 0.f);
        in(free_beyond_angle, "free_beyond_angle", 0.f);
        in(follows, "follows");
        in(follows_from_hip, "follows_from_hip");
        in(follows_look, "follows_look");
        in(follows_move, "follows_move");
        in(follows_to, "follows_to");
        in(snap, "snap");
        in(snap_leaves, "snap_leaves");
        in(snap_ends_at, "snap_ends_at");
    }
};
const Tuning::Table<AimAssistData> g_aim_assist{"engine_aim_assist"};

Fvector AimPoint(const CEntityAlive& target)
{
    Fvector point;
    target.Center(point);
    if (IKinematics* skeleton = target.Visual() ? target.Visual()->dcast_PKinematics() : nullptr)
    {
        for (const shared_str& bone : g_aim_assist->bones)
        {
            const u16 id = skeleton->LL_BoneID(bone);
            if (id == BI_NONE)
                continue;
            target.XFORM().transform_tiny(point, skeleton->LL_GetTransform(id).c);
            break;
        }
    }
    return point;
}

float HalfWidth(const CEntityAlive& target)
{
    const Fvector2& limits = g_aim_assist->half_width_limits;
    return clampr(target.Radius() * g_aim_assist->half_width, limits.x, limits.y);
}

bool InSight(const CActor& actor, const Fvector& eye, const Fvector& point)
{
    Fvector direction;
    direction.sub(point, eye);
    const float distance = direction.magnitude();
    if (distance < g_aim_assist->always_seen)
        return true;
    direction.div(distance);
    return !Level().ObjectSpace.RayTest(eye, direction, distance - g_aim_assist->stops_short,
        collide::rq_target(collide::rqtStatic | collide::rqtObstacle), nullptr, const_cast<CActor*>(&actor));
}
} // namespace

Fvector2 CAimAssist::Bearing(const Fvector& point) const
{
    Fvector to;
    to.sub(point, Device.vCameraPosition);
    const float ahead = to.dotproduct(Device.vCameraDirection);
    return { atan2f(to.dotproduct(Device.vCameraRight), ahead), atan2f(-to.dotproduct(Device.vCameraTop), ahead) };
}

CEntityAlive* CAimAssist::Pick(const CActor& actor, float cone)
{
    static xr_vector<ISpatial*> found;
    g_pGamePersistent->SpatialSpace.q_sphere(found, STYPE_COLLIDEABLE, Device.vCameraPosition, g_aim_assist->reach);

    struct Candidate
    {
        CEntityAlive* entity;
        Fvector point;
        float off;
    };
    xr_vector<Candidate> candidates;
    for (ISpatial* spatial : found)
    {
        CEntityAlive* entity = smart_cast<CEntityAlive*>(spatial->dcast_GameObject());
        if (!entity || entity == &actor || !entity->g_Alive() || !entity->is_relation_enemy(&actor))
            continue;
        const Fvector point = AimPoint(*entity);
        const float off = Bearing(point).magnitude();
        if (off < cone)
            candidates.push_back({ entity, point, off });
    }
    std::ranges::sort(candidates, {}, &Candidate::off);
    if (candidates.size() > g_aim_assist->most)
        candidates.resize(g_aim_assist->most);
    for (const Candidate& candidate : candidates)
    {
        if (InSight(actor, Device.vCameraPosition, candidate.point))
            return candidate.entity;
    }
    return nullptr;
}

Fvector2 CAimAssist::Update(const CActor& actor, float look, float move, float dt)
{
    const bool aiming = actor.IsZoomAimingMode();
    const bool began = aiming && !m_was_aiming;
    m_was_aiming = aiming;

    if (!g_gamepad_aim_assist || !smart_cast<CWeapon*>(actor.inventory().ActiveItem()))
    {
        Reset();
        return {};
    }
    const bool full = g_gamepad_aim_assist == AimAssistFull;

    m_next_scan -= dt;
    if (m_next_scan <= 0.f || (began && full))
    {
        m_next_scan = g_aim_assist->looks_every;
        const CEntityAlive* target = Pick(actor, deg2rad(began ? g_aim_assist->cone_at_once : g_aim_assist->cone));
        const u16 id = target ? target->ID() : u16(-1);
        if (id != m_target)
        {
            m_target = id;
            m_last_direction = {};
        }
    }

    const CEntityAlive* target = smart_cast<CEntityAlive*>(Level().Objects.net_Find(m_target));
    if (!target || !target->g_Alive())
    {
        m_target = u16(-1);
        m_slow = 1.f;
        m_snap = 0.f;
        return {};
    }

    const AimAssistData& help = *g_aim_assist;
    const Fvector point = AimPoint(*target);
    const Fvector2 off = Bearing(point);
    const float away = off.magnitude();
    const float size = atanf(HalfWidth(*target) / _max(point.distance_to(Device.vCameraPosition), 1.f));

    // On the body the look is slowest, away from it it is free.
    const float free = clampr((away - size) / (size * help.free_beyond + deg2rad(help.free_beyond_angle)), 0.f, 1.f);
    const float slowest = (full ? help.slowest.x : help.slowest.y) + (aiming ? 0.f : help.slowest_from_hip);
    m_slow = slowest + (1.f - slowest) * free * free * (3.f - 2.f * free);

    Fvector2 turn{};

    // The enemy's own way across the view, the player's steps included, of which a part is followed.
    Fvector direction;
    direction.sub(point, Device.vCameraPosition).normalize_safe();
    if (m_last_direction.square_magnitude() > 0.5f && (look > help.follows_look.x || move > help.follows_move) &&
        look < help.follows_look.y)
    {
        Fvector before;
        before.mad(Device.vCameraPosition, m_last_direction, 10.f);
        const Fvector2 was = Bearing(before);
        const float follow =
            (full ? help.follows.x : help.follows.y) * (aiming ? 1.f : help.follows_from_hip) * (1.f - free);
        turn.set((off.x - was.x) * follow, (off.y - was.y) * follow);
        // Something teleported or stepped round a corner is not followed.
        if (turn.magnitude() > deg2rad(help.follows_to) * dt)
            turn = {};
    }
    m_last_direction = direction;

    if (began && full)
        m_snap = help.snap;
    if (!aiming || look > help.snap_ends_at)
        m_snap = 0.f;
    if (m_snap > 0.f)
    {
        // To the edge of the body, not to its middle: the last of it is the player's.
        const float share = clampr(dt / m_snap, 0.f, 1.f);
        const float left = _max(away - size * help.snap_leaves, 0.f);
        if (left > 0.f)
            turn.mad(off, share * left / away);
        m_snap -= dt;
    }
    return turn;
}
