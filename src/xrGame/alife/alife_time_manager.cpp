////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_time_manager.cpp
//	Created 	: 05.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALfie time manager class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_time_manager.h"
#include "base/date_time.h"

CALifeTimeManager::CALifeTimeManager(LPCSTR section) { init(section); }
CALifeTimeManager::~CALifeTimeManager() {}
void CALifeTimeManager::init(LPCSTR section)
{
    u32 years, months, days, hours, minutes, seconds;
    scan(pSettings->r_string(section, "start_time"), hours, ':', minutes, ':', seconds);
    scan(pSettings->r_string(section, "start_date"), days, '.', months, '.', years);
    m_start_game_time = generate_time(years, months, days, hours, minutes, seconds);
    m_time_factor = pSettings->r_float(section, "time_factor");
    m_normal_time_factor = pSettings->r_float(section, "normal_time_factor");
    m_game_time = m_start_game_time;
    m_start_time = Device.dwTimeGlobal;
}

void CALifeTimeManager::save(IWriter& memory_stream)
{
    settle();
    memory_stream.open_chunk(GAME_TIME_CHUNK_DATA);
    memory_stream.w(&m_game_time, sizeof(m_game_time));
    memory_stream.w_float(time_factor());
    memory_stream.w_float(m_normal_time_factor);
    memory_stream.close_chunk();
};

void CALifeTimeManager::load(IReader& file_stream)
{
    R_ASSERT2(file_stream.find_chunk(GAME_TIME_CHUNK_DATA), "Can't find chunk GAME_TIME_CHUNK_DATA!");
    file_stream.r(&m_game_time, sizeof(m_game_time));
    m_time_factor = file_stream.r_float();
    m_normal_time_factor = file_stream.r_float();
    m_start_time = Device.dwTimeGlobal;
};

void CALifeTimeManager::hold_time_factor(const shared_str& who, float time_factor)
{
    settle();
    std::erase_if(m_holds, [&who](const Hold& hold) { return hold.who == who; });
    m_holds.push_back({who, time_factor});
}

void CALifeTimeManager::release_time_factor(const shared_str& who)
{
    settle();
    std::erase_if(m_holds, [&who](const Hold& hold) { return hold.who == who; });
}
