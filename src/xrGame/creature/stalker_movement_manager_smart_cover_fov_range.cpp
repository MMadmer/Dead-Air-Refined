////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_smart_cover_fov_range.cpp
//	Created 	: 14.02.2008
//	Modified	: 14.02.2008
//	Author		: Dmitriy Iassenev
//	Description : stalker movement manager class with smart covers fov and range stuff
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "base/memory_space.h"
#include "creature/cover_manager.h"
#include "creature/smart_cover.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "creature/smart_cover_description.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"

bool stalker_movement_manager_smart_cover::fill_enemy_position(Fvector& position) const
{
    if (m_current.cover_fire_position())
    {
        position = *m_current.cover_fire_position();
        return (true);
    }

    CEntityAlive const* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    position = object().memory().memory(enemy).m_object_params.m_position;
    return (true);
}

bool stalker_movement_manager_smart_cover::enemy_in_fov() const
{
    if (!m_current.cover())
        return (false);

    Fvector position;
    if (!fill_enemy_position(position))
        return (false);

    float value;
    if (m_current.cover()->best_loophole(position, value, false, true))
        return (true);

    return (in_current_loophole_fov(position) && in_current_loophole_range(position));
}

stalker_movement_manager_smart_cover::target_place stalker_movement_manager_smart_cover::place(
    shared_str const& cover_id, shared_str const& loophole_id) const
{
    cover_type const* const cover = ai().cover_manager().smart_cover(cover_id);
    return { cover, cover ? cover->get_description()->get_loophole(loophole_id) : nullptr };
}

stalker_movement_manager_smart_cover::target_place stalker_movement_manager_smart_cover::current_place() const
{
    if (m_current.cover())
        return { m_current.cover(), m_current.cover_loophole() };

    return (place(m_enter_cover_id, m_enter_loophole_id));
}

bool stalker_movement_manager_smart_cover::in_fov(
    shared_str const& cover_id, shared_str const& loophole_id, Fvector const& object_position) const
{
    const auto asked = place(cover_id, loophole_id);
    return (asked && asked.cover->is_position_in_fov(*asked.loophole, object_position));
}

bool stalker_movement_manager_smart_cover::in_current_loophole_fov(Fvector const& position) const
{
    const auto current = current_place();
    return (current && current.cover->is_position_in_fov(*current.loophole, position));
}

bool stalker_movement_manager_smart_cover::in_range(
    shared_str const& cover_id, shared_str const& loophole_id, Fvector const& object_position) const
{
    const auto asked = place(cover_id, loophole_id);
    return (asked && asked.cover->is_position_in_range(*asked.loophole, object_position));
}

bool stalker_movement_manager_smart_cover::in_current_loophole_range(Fvector const& position) const
{
    const auto current = current_place();
    return (current && current.cover->is_position_in_range(*current.loophole, position));
}
