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

u32 g_gamepad_aim_assist = AimAssistFull;

namespace
{
constexpr float Range = 60.f;
constexpr float ScanPeriod = 0.1f;
constexpr float SnapTime = 0.16f;

Fvector AimPoint(const CEntityAlive& target)
{
    Fvector point;
    target.Center(point);
    if (IKinematics* skeleton = target.Visual() ? target.Visual()->dcast_PKinematics() : nullptr)
    {
        for (pcstr bone : { "bip01_spine2", "bip01_spine1", "bip01_spine" })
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

float HalfWidth(const CEntityAlive& target) { return clampr(target.Radius() * 0.3f, 0.25f, 0.7f); }

bool InSight(const CActor& actor, const Fvector& eye, const Fvector& point)
{
    Fvector direction;
    direction.sub(point, eye);
    const float distance = direction.magnitude();
    if (distance < 0.5f)
        return true;
    direction.div(distance);
    return !Level().ObjectSpace.RayTest(eye, direction, distance - 0.3f,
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
    g_pGamePersistent->SpatialSpace.q_sphere(found, STYPE_COLLIDEABLE, Device.vCameraPosition, Range);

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
    if (candidates.size() > 4)
        candidates.resize(4);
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
        m_next_scan = ScanPeriod;
        const CEntityAlive* target = Pick(actor, deg2rad(began ? 9.f : 6.f));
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

    const Fvector point = AimPoint(*target);
    const Fvector2 off = Bearing(point);
    const float away = off.magnitude();
    const float size = atanf(HalfWidth(*target) / _max(point.distance_to(Device.vCameraPosition), 1.f));

    // On the body the look is slowest, two and a half bodies away it is free.
    const float free = clampr((away - size) / (size * 1.5f + deg2rad(0.4f)), 0.f, 1.f);
    const float slowest = (full ? 0.5f : 0.7f) + (aiming ? 0.f : 0.12f);
    m_slow = slowest + (1.f - slowest) * free * free * (3.f - 2.f * free);

    Fvector2 turn{};

    // The enemy's own way across the view, the player's steps included, of which a part is followed.
    Fvector direction;
    direction.sub(point, Device.vCameraPosition).normalize_safe();
    if (m_last_direction.square_magnitude() > 0.5f && (look > 0.05f || move > 0.05f) && look < 0.95f)
    {
        Fvector before;
        before.mad(Device.vCameraPosition, m_last_direction, 10.f);
        const Fvector2 was = Bearing(before);
        const float follow = (full ? 0.55f : 0.3f) * (aiming ? 1.f : 0.6f) * (1.f - free);
        turn.set((off.x - was.x) * follow, (off.y - was.y) * follow);
        // Something teleported or stepped round a corner is not followed.
        if (turn.magnitude() > deg2rad(90.f) * dt)
            turn = {};
    }
    m_last_direction = direction;

    if (began && full)
        m_snap = SnapTime;
    if (!aiming || look > 0.6f)
        m_snap = 0.f;
    if (m_snap > 0.f)
    {
        // To the edge of the body, not to its middle: the last of it is the player's.
        const float share = clampr(dt / m_snap, 0.f, 1.f);
        const float left = _max(away - size * 0.6f, 0.f);
        if (left > 0.f)
            turn.mad(off, share * left / away);
        m_snap -= dt;
    }
    return turn;
}
