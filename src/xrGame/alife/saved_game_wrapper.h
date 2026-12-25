////////////////////////////////////////////////////////////////////////////
//	Module 		: saved_game_wrapper.h
//	Created 	: 21.02.2006
//  Modified 	: 21.02.2006
//	Author		: Dmitriy Iassenev
//	Description : saved game wrapper class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/alife_space.h"
#include "xrAICore/Navigation/game_graph_space.h"

class CSavedGameWrapper
{
public:
    using _TIME_ID = ALife::_TIME_ID;
    using _LEVEL_ID = GameGraph::_LEVEL_ID;

private:
    _TIME_ID m_game_time;
    _LEVEL_ID m_level_id;
    shared_str m_level_name;
    float m_actor_health;

public:
    CSavedGameWrapper(LPCSTR saved_game_name);
    static bool saved_game_exist(LPCSTR saved_game_name);
    static bool valid_saved_game(LPCSTR saved_game_name);
    // Ends or takes back what an interrupted save has left: of one name, once the save being written has its files, and of
    // the whole folder. False: neither can be done now.
    static bool settle(LPCSTR saved_game_name);
    static bool settle_all();
    inline const _TIME_ID& game_time() const;
    inline const _LEVEL_ID& level_id() const;
    inline LPCSTR level_name() const;
    inline const float& actor_health() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#include "alife/saved_game_wrapper_inline.h"
