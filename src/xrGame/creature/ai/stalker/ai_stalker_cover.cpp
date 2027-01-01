////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_cover.cpp
//	Created 	: 25.04.2006
//  Modified 	: 25.04.2006
//	Author		: Dmitriy Iassenev
//	Description :
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/cover_point.h"
#include "creature/cover_evaluators.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "creature/stalker_movement_restriction.h"
#include "xrAICore/Navigation/level_graph.h"
#include "item/inventory_item.h"
#include "creature/agent_member_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/smart_cover.h"
#include "item/Weapon.h"
#include "creature/da_ai_tactics.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "creature/mind_events.h"
#include "creature/agent_manager.h"
#include "creature/CustomMonster.h"
#include "creature/danger_location.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/member_order.h"
#include "creature/object_handler.h"
#include "creature/smart_cover_loophole.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "base/inventory_space.h"
#include "creature/stalker_data.h"

namespace
{
// configs\engine\stalker_cover.ltx, metres
struct CoverWeaponsData
{
    float nearest, farthest;
    float pistol, shotgun, sniper, other;
    float worse_by; // of the value of a cover

    void Read(const Tuning::Section& in)
    {
        in(nearest, "nearest");
        in(farthest, "farthest");
        in(pistol, "pistol");
        in(shotgun, "shotgun");
        in(sniper, "sniper");
        in(other, "other");
        in(worse_by, "worse_by");
    }
};
const Tuning::Table<CoverWeaponsData> g_cover_weapons{"engine_stalker_cover_weapons"};
} // namespace

void CAI_Stalker::subscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate)
{
    VERIFY(m_cover_delegates.end() == std::find(m_cover_delegates.begin(), m_cover_delegates.end(), delegate));
    m_cover_delegates.push_back(delegate);
}

void CAI_Stalker::unsubscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate)
{
    cover_delegates::iterator I = std::find(m_cover_delegates.begin(), m_cover_delegates.end(), delegate);
    VERIFY(I != m_cover_delegates.end());
    m_cover_delegates.erase(I);
}

void CAI_Stalker::on_best_cover_changed(const CCoverPoint* new_cover, const CCoverPoint* old_cover)
{

    cover_delegates::const_iterator I = m_cover_delegates.begin();
    cover_delegates::const_iterator E = m_cover_delegates.end();
    for (; I != E; ++I)
        (*I)(new_cover, old_cover);
}

void CAI_Stalker::compute_enemy_distances(float& minimum_enemy_distance, float& maximum_enemy_distance)
{
    minimum_enemy_distance = g_cover_weapons->nearest;
    maximum_enemy_distance = g_cover_weapons->farthest;

    if (!best_weapon())
        return;

    // Doctrine: the band of the weapon class ([ai_weapon_classes]) instead of the fixed metres by ef_weapon_type.
    if (DaAi::Tactics::cover_distances(*this, minimum_enemy_distance, maximum_enemy_distance))
        return;

    const int weapon_type = best_weapon()->object().ef_weapon_type();
    switch (StalkerSpace::convert_weapon_type(weapon_type))
    {
    case StalkerSpace::WeaponTypes::Pistol:
        maximum_enemy_distance = g_cover_weapons->pistol;
        break;

    case StalkerSpace::WeaponTypes::Shotgun:
        maximum_enemy_distance = g_cover_weapons->shotgun;
        break;

    case StalkerSpace::WeaponTypes::SniperRifle:
        minimum_enemy_distance = g_cover_weapons->sniper;
        break;

    default:
        maximum_enemy_distance = g_cover_weapons->other;
        break;
    }

    minimum_enemy_distance = std::min(minimum_enemy_distance, maximum_enemy_distance);
    maximum_enemy_distance = std::max(minimum_enemy_distance, maximum_enemy_distance);
}

const CCoverPoint* CAI_Stalker::find_best_cover(const Fvector& position_to_cover_from)
{
    float minimum_enemy_distance, maximum_enemy_distance;
    compute_enemy_distances(minimum_enemy_distance, maximum_enemy_distance);

    if (!best_weapon())
        m_ce_best->can_use_smart_covers(false);
    else
    {
        CWeapon* weapon = smart_cast<CWeapon*>(best_weapon());
        if (!weapon)
            m_ce_best->can_use_smart_covers(false);
        else
        {
            if (weapon->BaseSlot() != INV_SLOT_3)
                m_ce_best->can_use_smart_covers(false);
            else
                m_ce_best->can_use_smart_covers(true);
        }
    }

    m_ce_best->setup(position_to_cover_from, minimum_enemy_distance, maximum_enemy_distance, minimum_enemy_distance);
    const CCoverPoint* point =
        ai().cover_manager().best_cover(Position(), g_stalker_cover->around, *m_ce_best,
            CStalkerMovementRestrictor(this, true));
    if (point)
    {
        DaAi::Tactics::on_cover_search(*this, true);
        return (point);
    }

    m_ce_best->setup(position_to_cover_from, minimum_enemy_distance, maximum_enemy_distance, minimum_enemy_distance);
    point = ai().cover_manager().best_cover(
        Position(), g_stalker_cover->farther_around, *m_ce_best, CStalkerMovementRestrictor(this, true));
    DaAi::Tactics::on_cover_search(*this, !!point);
    return (point);
}

float CAI_Stalker::best_cover_value(const Fvector& position_to_cover_from)
{
    m_ce_best->setup(position_to_cover_from, g_cover_weapons->nearest, g_cover_weapons->farthest,
        g_cover_weapons->nearest);
    // Scored covers are judged from the cover itself: a walk away to look out or detour must not make the held cover
    // look worse and send the combat planner back to a new one.
    const bool from_cover = m_best_cover && DaAi::Tactics::held_cover_from_cover(*this);
    m_ce_best->initialize(from_cover ? m_best_cover->position() : Position(), true);
    m_ce_best->evaluate(m_best_cover, CStalkerMovementRestrictor(this, true).weight(m_best_cover));
    return (m_ce_best->best_value());
}

void CAI_Stalker::best_cover_can_try_advance()
{
    if (!m_best_cover_actual)
        return;

    if (m_best_cover_advance_cover == m_best_cover)
        return;

    m_best_cover_can_try_advance = true;
}

void CAI_Stalker::update_best_cover_actuality(const Fvector& position_to_cover_from)
{
    if (!m_best_cover_actual)
        return;

    if (!m_best_cover)
    {
        m_best_cover_actual = false;
        return;
    }

    if (m_best_cover->m_is_smart_cover)
    {
        float value;
        smart_cover::cover const* cover = static_cast<smart_cover::cover const*>(m_best_cover);
        smart_cover::loophole* loophole = cover->best_loophole(
            position_to_cover_from, value, false, movement().current_params().cover() == m_best_cover);
        if (!loophole)
        {
            m_ce_best->invalidate();
            m_best_cover_actual = false;
            return;
        }
    }

    if (m_best_cover->position().distance_to_sqr(position_to_cover_from) < _sqr(g_cover_weapons->nearest))
    {
        m_best_cover_actual = false;
        return;
    }

    float cover_value = best_cover_value(position_to_cover_from);
    if (cover_value >= m_best_cover_value + g_cover_weapons->worse_by)
    {
        m_best_cover_actual = false;
        return;
    }

    if (false) //! m_best_cover_can_try_advance)
        return;

    if (m_best_cover_advance_cover == m_best_cover)
        return;

    m_best_cover_advance_cover = m_best_cover;
    m_best_cover_can_try_advance = false;

    m_ce_best->setup(position_to_cover_from, g_cover_weapons->nearest, g_cover_weapons->farthest,
        g_cover_weapons->nearest);
    m_best_cover =
        ai().cover_manager().best_cover(Position(), g_stalker_cover->around, *m_ce_best,
            CStalkerMovementRestrictor(this, true));
}

const CCoverPoint* CAI_Stalker::best_cover(const Fvector& position_to_cover_from)
{

    update_best_cover_actuality(position_to_cover_from);

    if (m_best_cover_actual)
    {
        agent_manager().member().member(this).cover(m_best_cover);
        return (m_best_cover);
    }

    m_best_cover_actual = true;

    const CCoverPoint* best_cover = find_best_cover(position_to_cover_from);
    if (best_cover != m_best_cover)
    {
        on_best_cover_changed(best_cover, m_best_cover);
        m_best_cover = best_cover;
        m_best_cover_advance_cover = nullptr;
        m_best_cover_can_try_advance = false;
    }

    m_best_cover_value = m_best_cover ? best_cover_value(position_to_cover_from) : flt_max;

    agent_manager().member().member(this).cover(m_best_cover);

    return (m_best_cover);
}

void CAI_Stalker::on_restrictions_change()
{
    inherited::on_restrictions_change();
    m_best_cover_actual = false;
}

void CAI_Stalker::on_enemy_change(const CEntityAlive* enemy)
{
    inherited::on_enemy_change(enemy);
    m_item_actuality = false;
    m_best_item_frame = u32(-1);
    m_best_cover_actual = false;
    MindEvents::person_enemy(*this, memory().enemy().selected(), enemy);
}

void CAI_Stalker::on_danger_location_add(const CDangerLocation& location)
{
    if (!m_best_cover)
        return;

    if (m_best_cover->position().distance_to_sqr(location.position()) <= _sqr(location.m_radius))
    {
        m_best_cover_actual = false;
    }
}

void CAI_Stalker::on_danger_location_remove(const CDangerLocation& location)
{
    if (!m_best_cover)
    {
        if (Position().distance_to_sqr(location.position()) <= _sqr(location.m_radius))
        {
            m_best_cover_actual = false;
        }

        return;
    }

    if (m_best_cover->position().distance_to_sqr(location.position()) <= _sqr(location.m_radius))
    {
        m_best_cover_actual = false;
    }
}

void CAI_Stalker::on_cover_blocked(const CCoverPoint* cover)
{
    m_best_cover_actual = false;
}

void CAI_Stalker::best_cover_invalidate() { m_best_cover_actual = false; }
bool CAI_Stalker::use_smart_covers_only() const
{
    VERIFY(m_ce_best);
    return (m_ce_best->use_smart_covers_only());
}

void CAI_Stalker::use_smart_covers_only(bool value)
{
    VERIFY(m_ce_best);
    m_ce_best->use_smart_covers_only(value);
}
