// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ground_mover.h"

#include "creature/CustomMonster.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"

#include "xrPhysics/IColisiondamageInfo.h"

#include <utility>
#include "Common/world/BodyFrame.h"
#include "Common/world/MotionTarget.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/Path.h"

#ifdef DEBUG
#include "base/PHDebug.h"

#define DBG_PH_MOVE_CONDITIONS(c) c
#else // DEBUG
#define DBG_PH_MOVE_CONDITIONS(c)
#endif // DEBUG

void CGroundMover::take_collision_hit()
{
    // A blow hurts once, however long the body then stays out of the physics.
    const float lost = std::exchange(m_control.gcontact_HealthLost, 0.f);
    if (m_object.g_Alive() && !fsimilar(0.f, lost))
    {
        const ICollisionDamageInfo* di = m_control.CollisionDamageInfo();
        VERIFY(di);
        Fvector dir;
        di->HitDir(dir);

        SHit HDS = SHit(lost, dir, di->DamageInitiator(), m_control.ContactBone(), di->HitPos(), 0.f, di->HitType(),
            0.0f, false);
        m_object.TakeHit(HDS);
    }
}

CGroundMover::CGroundMover(CCustomMonster& object, CPHMovementControl& control, const xr_vector<Nav::PathPoint>& path,
    u32& point, xr_vector<IGameObject*>& near_objects)
    : m_object(object), m_control(control), m_path(path), m_point(point), m_near(near_objects)
{
}

bool CGroundMover::alone(const Fvector& place)
{
    // What walks by the physics goes on so a little farther out.
    m_near.clear();
    Level().ObjectSpace.GetNearest(m_near, place, 2.f + (m_control.IsCharacterEnabled() ? 0.5f : 0.f), &m_object);
#ifdef DEBUG
    if (ph_dbg_draw_mask.test(phDbgNeverUseAiPhMove))
        return false;
    if (ph_dbg_draw_mask.test(phDbgAlwaysUseAiPhMove))
        return true;
#endif
    return m_near.empty();
}

void CGroundMover::push(float speed)
{
    float precision = 0.5f;
    m_control.Calculate(m_path, speed, m_point, precision);
}

Fvector CGroundMover::carry(const Fvector& place, const Fvector& velocity)
{
    if (!m_control.PhysicsOnlyMode())
        m_control.SetCharacterVelocity(velocity);
    m_control.SetPosition(place);
    m_control.DisableCharacter();
    m_control.b_exect_position = true;
    return place;
}

Fvector CGroundMover::move(const Nav::Step& step, const MotionTarget& target, float)
{
    const bool alone = this->alone(step.position);
    m_control.SetLocomotion(target.mode, target.up);

    // It never goes quite straight up or down, whatever that is where it goes.
    constexpr float steepest = 0.9f, leans = 0.8f;
    const BodyFrame& frame = m_control.Frame();
    Fvector velocity = Fvector(step.direction).normalize_safe();
    if (const float climbs = frame.height(velocity); _abs(climbs) > steepest)
        velocity = frame.flat(velocity).mad(frame.up, climbs > 0.f ? leans : -leans);
    velocity.normalize_safe();
    velocity.mul(target.speed);
    if (alone)
        return carry(target.point, velocity);

    if (!m_control.PhysicsOnlyMode())
        m_control.SetCharacterVelocity(velocity);
    Fvector place = target.point;
    if (DBG_PH_MOVE_CONDITIONS(!ph_dbg_draw_mask.test(phDbgNeverUseAiPhMove) &&) !m_control.TryPosition(place))
    {
        push(target.speed);
        take_collision_hit();
    }
    else
    {
        DBG_PH_MOVE_CONDITIONS(if (ph_dbg_draw_mask.test(phDbgNeverUseAiPhMove)) {
            m_control.SetPosition(place);
            m_control.DisableCharacter();
        })
        m_control.b_exect_position = true;
    }
    m_control.GetPosition(place);
    return place;
}

Fvector CGroundMover::stand()
{
    Fvector place = m_object.Position();
    DBG_PH_MOVE_CONDITIONS(if (ph_dbg_draw_mask.test(phDbgNeverUseAiPhMove)) {
        m_control.SetPosition(place);
        if (m_control.CharacterExist())
            m_control.DisableCharacter();
    })
    if (m_control.IsCharacterEnabled())
    {
        push(0.f);
        m_control.GetPosition(place);
    }
    else if (!m_control.PhysicsOnlyMode())
        m_control.SetCharacterVelocity({}); // what it was led with
    take_collision_hit();
    return place;
}
