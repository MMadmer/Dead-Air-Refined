////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_params.cpp
//	Created 	: 23.12.2005
//  Modified 	: 23.12.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement parameters class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_movement_params.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "creature/smart_cover.h"
#include "creature/smart_cover_description.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/GameObject.h"
#include "creature/smart_cover_loophole.h"
#include "creature/stalker_movement_manager_base.h"

static const u32 time_before_selection = 2000;

stalker_movement_params& stalker_movement_params::operator=(stalker_movement_params const& rhs)
{
    m_body_state = rhs.m_body_state;
    m_movement_type = rhs.m_movement_type;
    m_mental_state = rhs.m_mental_state;
    m_path_type = rhs.m_path_type;
    m_detail_path_type = rhs.m_detail_path_type;

    m_desired_position_impl = rhs.m_desired_position_impl;
    m_desired_position = rhs.m_desired_position ? &m_desired_position_impl : nullptr;

    m_desired_direction_impl = rhs.m_desired_direction_impl;
    m_desired_direction = rhs.m_desired_direction ? &m_desired_direction_impl : nullptr;

    m_cover_id = rhs.m_cover_id;
    m_cover_loophole_id = rhs.m_cover_loophole_id;
    m_cover_fire_object = rhs.m_cover_fire_object;

    m_cover_fire_position_impl = rhs.m_cover_fire_position_impl;
    m_cover_fire_position = rhs.m_cover_fire_position ? &m_cover_fire_position_impl : nullptr;

    m_selected_loophole_actual = rhs.m_selected_loophole_actual;
    m_last_selection_time = rhs.m_last_selection_time;
    m_cover_selected_loophole = rhs.m_cover_selected_loophole;

    return (*this);
}

bool stalker_movement_params::equal_to_target(stalker_movement_params const& target) const
{
    if (m_detail_path_type != target.m_detail_path_type)
        return (false);

    if (m_path_type != target.m_path_type)
        return (false);

    if (m_mental_state != target.m_mental_state)
        return (false);

    if (m_movement_type != target.m_movement_type)
        return (false);

    if (m_body_state != target.m_body_state)
        return (false);

    if (!m_desired_direction_impl.similar(target.m_desired_direction_impl))
        return (false);

    if (!m_desired_position_impl.similar(target.m_desired_position_impl))
        return (false);

    if (m_cover_id != target.m_cover_id)
        return (false);

    if (m_cover_fire_object != target.m_cover_fire_object)
        return (false);

    if (!m_cover_fire_position_impl.similar(target.m_cover_fire_position_impl))
        return (false);

    if (!target.m_cover_loophole)
    {
        if (m_cover_loophole != target.m_cover_selected_loophole)
            return (false);
    }
    else
    {
        if (m_cover_loophole != target.m_cover_loophole)
            return (false);
    }

    return (true);
}

void stalker_movement_params::cover_id(shared_str const& cover_id)
{
    if (m_cover_id == cover_id)
        return;

    m_cover_id = cover_id;

    cover_loophole_id("");
    VERIFY(!m_cover_loophole);

    m_selected_loophole_actual = false;
    m_cover_selected_loophole = nullptr;

    if (!cover_id.size())
    {
        m_cover = nullptr;
        return;
    }

    m_cover = ai().cover_manager().smart_cover(cover_id);
    if (!m_cover)
    {
        Msg("! There is no smart cover [%s] on the level, selection cancelled", cover_id.c_str());
        m_cover_id = "";
    }
}

void stalker_movement_params::cover_fire_object(CGameObject const* object)
{
    m_cover_fire_object = object;
    if (!object)
        return;

    m_cover_fire_position = nullptr;
    m_cover_fire_position_impl.set(flt_max, flt_max, flt_max);
}

void stalker_movement_params::cover_loophole_id(shared_str const& loophole_id)
{
    cover_fire_object(nullptr);
    cover_fire_position(nullptr);

    if (m_cover_loophole_id == loophole_id)
        return;

    m_cover_loophole_id = loophole_id;
    m_selected_loophole_actual = false;
    m_cover_selected_loophole = nullptr;

    if (!loophole_id.size())
    {
        m_cover_loophole = nullptr;
        return;
    }

    VERIFY(m_cover);
    // cover and loophole ids come from mod configs. A failure has to leave the state
    // CONSISTENT: an id without a loophole pointer makes every smart-cover evaluator
    // answer "no action available" forever, which reads as an NPC standing in cover and
    // doing nothing. Clear the id too - that is the legal "not in a loophole" state the
    // empty-id branch above produces.
    if (!m_cover || !m_cover->get_description())
    {
        m_cover_loophole_id = "";
        m_cover_loophole = nullptr;
        return;
    }

    const auto predicate = [loophole_id](const smart_cover::loophole* loophole)
    {
        return (loophole->id()._get() == loophole_id._get());
    };

    const auto& loopholes = m_cover->get_description()->loopholes();
    const auto i = std::find_if(loopholes.begin(), loopholes.end(), predicate);

    VERIFY2(i != loopholes.end(),
        make_string("loophole [%s] not present in smart_cover [%s]", loophole_id.c_str(), m_cover_id.c_str()));
    if (i == loopholes.end())
    {
        Msg("! Smart cover '%s' has no loophole '%s', selection cancelled", m_cover_id.c_str(),
            loophole_id.c_str());
        m_cover_loophole_id = "";
        m_cover_loophole = nullptr;
        return;
    }

    m_cover_loophole = *i;
}

void stalker_movement_params::actualize_loophole() const
{
    if (m_selected_loophole_actual)
    {
        if (!m_cover || !m_cover_selected_loophole || m_cover->get_description()->get_loophole(m_cover_selected_loophole->id()))
        {
            if (m_last_selection_time + time_before_selection > Device.dwTimeGlobal)
                return;
        }
    }

    m_selected_loophole_actual = true;
    m_last_selection_time = Device.dwTimeGlobal;

    float value;
    Fvector position = m_manager->position_to_cover_from();
    m_cover_selected_loophole =
        m_cover->best_loophole(position, value, true, m_manager->current_params().cover() == m_cover);
}

LPCSTR stalker_movement_params::cover_loophole_id() const
{
    VERIFY(m_cover);

    if (m_cover_loophole)
    {
        VERIFY(m_cover_loophole_id == m_cover_loophole->id());
        VERIFY(m_cover->get_description()->get_loophole(m_cover_loophole_id));
        return (m_cover_loophole_id.c_str());
    }

    actualize_loophole();
    VERIFY(!m_cover_selected_loophole || m_cover->get_description()->get_loophole(m_cover_selected_loophole->id()));
    return (m_cover_selected_loophole ? m_cover_selected_loophole->id().c_str() : "");
}

smart_cover::loophole const* stalker_movement_params::cover_loophole() const
{
    VERIFY(m_cover);

    if (m_cover_loophole)
    {
        VERIFY(m_cover_loophole_id == m_cover_loophole->id());
        VERIFY(m_cover->get_description()->get_loophole(m_cover_loophole_id));
        return (m_cover_loophole);
    }

    actualize_loophole();
    VERIFY(!m_cover_selected_loophole || m_cover->get_description()->get_loophole(m_cover_selected_loophole->id()));
    return (m_cover_selected_loophole);
}
