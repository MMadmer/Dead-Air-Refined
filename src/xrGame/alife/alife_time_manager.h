////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_time_manager.h
//	Created 	: 05.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife time manager class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/object_interfaces.h"
#include "base/alife_space.h"

class CALifeTimeManager
{
private:
    struct Hold
    {
        shared_str who;
        float factor;
    };

    ALife::_TIME_ID m_game_time;
    float m_time_factor; // the usual one
    float m_normal_time_factor;
    u32 m_start_time;
    xr_vector<Hold> m_holds; // over the usual factor, the last one runs

private:
    ALife::_TIME_ID m_start_game_time;

    IC void settle();

public:
    CALifeTimeManager(LPCSTR section);
    virtual ~CALifeTimeManager();
    virtual void save(IWriter& memory_stream);
    virtual void load(IReader& file_stream);
    void init(LPCSTR section);
    IC ALife::_TIME_ID start_game_time() const;
    // The configs say it for a new game; the save of a game keeps it in the record of the life, which gives it back here.
    IC void set_start_game_time(ALife::_TIME_ID time);
    IC ALife::_TIME_ID game_time() const;
    IC void set_game_time(ALife::_TIME_ID time);
    // The factor the clock goes by: the last one held, or the usual one. The save keeps this one; who holds a factor holds it
    // anew after a load.
    IC float time_factor() const;
    IC void set_time_factor(float time_factor);
    // The factor that is there while nobody holds another, and comes back when the last hold is let go.
    IC float usual_time_factor() const;
    IC void set_usual_time_factor(float time_factor);
    // Somebody's factor for as long as a thing of his lasts (a surge, a storm). Who holds one already becomes the last.
    void hold_time_factor(const shared_str& who, float time_factor);
    void release_time_factor(const shared_str& who);
    IC float normal_time_factor() const;
    IC void change_game_time(u32 value);
    IC void set_game_time_factor(ALife::_TIME_ID gameTime, const float timeFactor);
};

#include "alife/alife_time_manager_inline.h"
