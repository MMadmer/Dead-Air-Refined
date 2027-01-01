////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_time_manager_inline.h
//	Created 	: 05.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife time manager class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/alife_space.h"

IC float CALifeTimeManager::time_factor() const { return m_holds.empty() ? m_time_factor : m_holds.back().factor; }
IC float CALifeTimeManager::usual_time_factor() const { return m_time_factor; }

IC ALife::_TIME_ID CALifeTimeManager::start_game_time() const { return m_start_game_time; }
IC void CALifeTimeManager::set_start_game_time(ALife::_TIME_ID time) { m_start_game_time = time; }
IC ALife::_TIME_ID CALifeTimeManager::game_time() const
{
    return (m_game_time + ALife::_TIME_ID(double(time_factor()) * double(Device.dwTimeGlobal - m_start_time)));
};

// What has gone by with the factor of now is counted before the factor changes.
IC void CALifeTimeManager::settle() { set_game_time(game_time()); }

IC void CALifeTimeManager::set_game_time(ALife::_TIME_ID time)
{
    m_game_time = time;
    m_start_time = Device.dwTimeGlobal;
}

IC void CALifeTimeManager::set_time_factor(float time_factor)
{
    settle();
    (m_holds.empty() ? m_time_factor : m_holds.back().factor) = time_factor;
}

IC void CALifeTimeManager::set_usual_time_factor(float time_factor)
{
    settle();
    m_time_factor = time_factor;
}

IC float CALifeTimeManager::normal_time_factor() const { return (m_normal_time_factor); }
IC void CALifeTimeManager::change_game_time(u32 value) { m_game_time += value; }

IC void CALifeTimeManager::set_game_time_factor(ALife::_TIME_ID gameTime, const float timeFactor)
{
    set_game_time(gameTime);
    set_time_factor(timeFactor);
}
