// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "item/HandsHold.h"

#include "item/player_hud.h"
#include "item/HandsDirector.h"

hands::Director* player_hands() { return g_player_hud ? &g_player_hud->director() : nullptr; }

void HandsHold::take(const hands::Request& request)
{
    hands::Director* const director = player_hands();
    if (director && !m_ticket)
        m_ticket = director->ask(request);
}

void HandsHold::give_back()
{
    if (hands::Director* const director = player_hands())
        director->yield(m_ticket);
    m_ticket = 0;
}
