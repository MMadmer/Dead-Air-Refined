// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/person_arms.h"

#include "base/ai_monster_space.h"
#include "base/object_handler_space.h"
#include "creature/ai/perception/transparency.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/da_ai_senses.h"
#include "creature/da_ai_tactics.h"
#include "creature/memory_manager.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "creature/object_handler_planner.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "item/Inventory.h"
#include "item/Missile.h"
#include "item/Weapon.h"
#include "item/WeaponKnife.h"
#include "item/inventory_item.h"
#include "object/entity_alive.h"
#include "object/visual_memory_manager.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/RenderVisual.h"
#include "alife/ai_trace.h"
#include "xrCDB/xr_collide_defs.h"

#include <utility>

namespace
{
// The first ten cases of a session and one of every five hundred.
void note_vain_aim(CAI_Stalker& npc, const CWeapon& weapon, const float off)
{
    static u32 s_cases = 0;
    ++s_cases;
    if (s_cases <= 10 || s_cases % 500 == 0)
        Msg("! [%s] aims [%s] in vain: the barrel stands %.0f degrees aside, he turns to the target (case %u)",
            npc.cName().c_str(), weapon.cNameSect().c_str(), off / barrel::degree, s_cases);
}

Fvector direction(const SRotation& turn) { return Fvector().setHP(-turn.yaw, -turn.pitch); }
} // namespace

void PersonArms::reset()
{
    m_laying.reset();
    m_patience.reset();
    m_swing.reset();
    m_shake.reset();
    m_reach = barrel::still_reach;
    m_thrown = m_astray = m_frame = m_next_watch = m_hindered = 0.f;
    m_item = u16(-1);
    m_hold = Hold::Eyes;
    m_ready = m_lets_go = m_walled = m_covered = false;
}

bool PersonArms::staged() const
{
    const CStalkerAnimationManager& animation = m_owner.animation();
    return animation.global_selector() || !animation.script_animations().empty();
}

PersonArms::Hold PersonArms::hold_of(CWeapon* const weapon) const
{
    // A knife is led by the eyes.
    if (!weapon || smart_cast<const CWeaponKnife*>(weapon))
        return Hold::Eyes;
    if (staged())
        return Hold::Scene;
    if (weapon->IsHidden() || weapon->IsHiding() || weapon->IsShowing() || weapon->GetState() == CWeapon::eReload ||
        weapon->GetState() == CWeapon::eSwitch ||
        (m_owner.CObjectHandler::planner().initialized() && m_owner.weapon_strapped(weapon)))
        return Hold::Down;

    // A model without hands leaves the weapon wherever it was.
    constexpr float farthest = 2.5f;
    const Shown shown = shown_by(*weapon);
    if (!_valid(shown.muzzle) || !_valid(shown.along) ||
        shown.muzzle.distance_to_sqr(m_owner.eye_matrix.c) > _sqr(farthest))
        return Hold::Eyes;
    return Hold::Barrel;
}

PersonArms::Shown PersonArms::shown_by(const CWeapon& weapon)
{
    const Fmatrix& place = weapon.XFORM();
    Shown shown;
    place.transform_tiny(shown.muzzle, weapon.Definition().fire_point);
    shown.grip = place.c;
    shown.along.normalize_safe(place.k);
    return shown;
}

Fvector PersonArms::sighted() const
{
    const MonsterSpace::SBoneRotation& head = m_owner.movement().m_head;
    const auto& look = m_owner.sniper_fire_mode() ? head.target : head.current;
    constexpr float nearest = .3f;
    return Fvector().mad(m_owner.eye_matrix.c, direction(look), _max(m_distance, nearest));
}

bool PersonArms::wants_to_fire(bool& aims) const
{
    using namespace ObjectHandlerSpace;

    const CObjectHandlerPlanner& planner = m_owner.CObjectHandler::planner();
    aims = false;
    if (!planner.initialized())
        return false;
    switch (planner.current_action_state_id())
    {
    case eWorldOperatorAimingReady1:
    case eWorldOperatorAimingReady2: aims = true; return false;
    case eWorldOperatorAim1:
    case eWorldOperatorAim2:
    case eWorldOperatorAimForceFull1:
    case eWorldOperatorAimForceFull2:
    case eWorldOperatorQueueWait1:
    case eWorldOperatorQueueWait2:
    case eWorldOperatorFire1:
    case eWorldOperatorFire2:
    case eWorldOperatorFireNoReload: aims = true; return true;
    default: return false;
    }
}

bool PersonArms::free_way(const Fvector& from, const Fvector& to) const
{
    Fvector way = Fvector().sub(to, from);
    const float length = way.magnitude();
    if (length < EPS_L)
        return true;
    way.div(length);

    collide::rq_result met;
    if (!DaAi::Sense::ray_pick(from, way, length, collide::rqtBoth, met, &m_owner))
        return true;
    return smart_cast<const CEntityAlive*>(met.O) ||
        Perception::transparency(met.O, met.element) > m_owner.memory().visual().transparency_threshold();
}

bool PersonArms::friend_ahead(const Shown& shown) const
{
    constexpr float past_him = 30.f; // metres
    collide::rq_result met;
    if (!DaAi::Sense::ray_pick(shown.muzzle, shown.along, m_distance + past_him, collide::rqtBoth, met, &m_owner))
        return false;
    const auto* const who = smart_cast<const CEntityAlive*>(met.O);
    return who && who->g_Alive() && !m_owner.is_relation_enemy(who);
}

// For the trace: what a blow has done to his aim.
void PersonArms::note_shake(const float off, const float cone, const float seconds)
{
    if (m_shake.share() > 0.f)
    {
        m_thrown = _max(m_thrown, off);
        m_astray += off > cone ? seconds : 0.f;
    }
    else if (m_thrown > 0.f)
    {
        AiTrace::put(AiTrace::Event::Shaken, m_owner.ID(), u32(m_thrown / barrel::degree * 100.f), u32(m_astray * 1000.f));
        m_thrown = m_astray = 0.f;
    }
}

void PersonArms::watch_muzzle(const Shown& shown, const Fvector& wanted, const float seconds)
{
    constexpr float every = .1f; // seconds
    constexpr float right_ahead = 2.f, left_to_target = .7f; // metres

    m_next_watch -= seconds;
    if (m_next_watch <= 0.f)
    {
        m_next_watch = every;
        const Fvector& eyes = m_owner.eye_matrix.c;
        const Fvector& feet = m_owner.Position();
        const Fvector chest = {(eyes.x + feet.x) * .5f, eyes.y - .25f, (eyes.z + feet.z) * .5f};
        m_walled = !free_way(chest, shown.muzzle);
        const float ahead = _min(right_ahead, m_distance - left_to_target);
        m_covered = !m_walled && ahead > 0.f &&
            !free_way(shown.muzzle, Fvector().mad(shown.muzzle, wanted, ahead));
    }
    m_hindered = m_walled || m_covered ? m_hindered + seconds : 0.f;
}

void PersonArms::follow(const float seconds, const bool turns)
{
    CInventoryItem* const item = m_owner.inventory().ActiveItem();
    follow_throw(item, seconds);
    m_shake.pass(seconds);
    const float held = 1.f - m_shake.share();

    if (const u16 id = item ? item->object().ID() : u16(-1); id != m_item)
    {
        m_item = id;
        m_patience.reset();
        m_hindered = 0.f;
    }

    auto* const weapon = smart_cast<CWeapon*>(item);
    m_hold = hold_of(weapon);
    if (m_hold != Hold::Barrel)
    {
        m_ready = m_hold != Hold::Down;
        m_hindered = 0.f;
        m_laying.relax(seconds);
        return;
    }

    bool aims;
    const bool fires = wants_to_fire(aims);
    // Nobody else moves the weapon of who is not seen, and he aims by the pose of every frame.
    if (aims)
        weapon->follow_hands();

    const Shown shown = shown_by(*weapon);
    const Fvector point = sighted();
    const Fvector from = barrel::origin(shown.muzzle, shown.grip, shown.along, point);
    const Fvector wanted = Fvector().sub(point, from).normalize_safe();
    const float off = barrel::between(shown.along, wanted);

    const auto& movement = m_owner.movement();
    const MonsterSpace::SBoneRotation& head = movement.m_head;
    const bool moves = !fis_zero(movement.speed());
    // A clip of the whole body has him: he is hit hard, or runs in a panic.
    const bool thrown = m_owner.animation().global().animation().valid();
    const bool looks = m_owner.sniper_fire_mode() ||
        barrel::between(direction(head.current), direction(head.target)) <= PI_DIV_8;
    const bool faces = angle_difference(movement.m_body.current.yaw, head.current.yaw) <= barrel::most_chest &&
        angle_difference(-movement.m_body.current.yaw, barrel::angles_of(shown.along).heading) <= barrel::most_aside;

    if (aims && turns && !thrown)
        m_laying.follow(barrel::way(shown.along, wanted), seconds * held);
    else
        m_laying.relax(seconds);

    const float usual = moves ? barrel::moving_reach : barrel::still_reach;
    if (aims)
        note_shake(off, barrel::cone(usual, moves, m_distance), seconds);
    if (fires && !thrown && looks && faces && held >= 1.f)
    {
        const bool lost = m_patience.lost();
        m_patience.count(off <= barrel::cone(usual, moves, m_distance),
            off <= barrel::cone(m_patience.reach(usual), moves, m_distance), seconds);
        if (!lost && m_patience.lost())
            note_vain_aim(m_owner, *weapon, off);
    }

    if (aims)
        watch_muzzle(shown, wanted, seconds);
    else
    {
        m_patience.reset();
        m_walled = m_covered = false;
        m_hindered = m_next_watch = 0.f;
    }

    // What stands right before the muzzle holds him back for a while only: there may be no better place than this one.
    // Neither is there for whom a script has put where he is, even if a wall is before his muzzle: only in a fight of his
    // own does he step away from it.
    constexpr float most_hindered = 3.f;
    const bool waits = m_hindered < most_hindered;
    const bool blocked = (m_walled && (waits || DaAi::Tactics::engine_combat(m_owner))) || (m_covered && waits);
    m_ready = aims && !thrown && looks && faces && !blocked;
    // A clip that never brings the weapon up does not disarm him: his rounds go where the barrel points.
    m_reach = m_patience.reach(usual) * held;
    const bool points = m_patience.over() || off <= barrel::cone(m_reach, moves, m_distance);
    // Struck in the middle of a burst he does not let the trigger go at once: the rounds go where the blow takes the barrel.
    const auto goes_on = [&] {
        return held < 1.f && fires && weapon->GetState() == CWeapon::eFire && off <= barrel::most_thrown &&
            !friend_ahead(shown);
    };
    m_ready = m_ready && (points || goes_on());
}

bool PersonArms::line(combat::Line& round) const
{
    if (m_hold != Hold::Barrel || !m_ready)
        return false;
    auto* const weapon = smart_cast<CWeapon*>(m_owner.inventory().ActiveItem());
    if (!weapon || weapon->ID() != m_item)
        return false;

    // The pose of this very frame, as the flash has it: a barrel that swings is elsewhere already than in the last one.
    weapon->get_LastFP();
    const Shown shown = shown_by(*weapon);
    const Fvector point = sighted();
    round.position = barrel::origin(shown.muzzle, shown.grip, shown.along, point);
    round.direction =
        barrel::brought(shown.along, Fvector().sub(point, round.position).normalize_safe(), m_reach);
    return true;
}

Fvector PersonArms::hand() const
{
    int palm, finger, other;
    m_owner.CObjectHandler::weapon_bones(palm, finger, other);
    IRenderVisual* const visual = m_owner.Visual();
    const IKinematics* const bones = visual ? visual->dcast_PKinematics() : nullptr;
    if (!bones || palm < 0)
        return Fvector().set(m_owner.Position()).add(Fvector().set(0.f, 1.7f, 0.f));
    Fvector place;
    m_owner.XFORM().transform_tiny(place, bones->LL_GetTransform(u16(palm)).c);
    return place;
}

void PersonArms::follow_throw(CInventoryItem* const item, const float seconds)
{
    const float between_poses = std::exchange(m_frame, seconds);
    const auto* const missile = smart_cast<const CMissile*>(item);
    if (!missile || missile->GetState() != CMissile::eThrow)
    {
        m_swing.reset();
        m_lets_go = false;
        return;
    }
    // Nobody else has the body of who is not seen posed.
    if (IRenderVisual* const visual = m_owner.Visual())
    {
        if (IKinematics* const bones = visual->dcast_PKinematics())
            bones->AskPose();
    }
    const float ahead = Fvector().sub(hand(), m_owner.Position()).dotproduct(m_owner.XFORM().k);
    if (m_swing.passes(ahead, between_poses))
        m_lets_go = true;
}
