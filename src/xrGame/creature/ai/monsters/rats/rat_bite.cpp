// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/rats/rat_bite.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "creature/ai/monsters/rats/ai_rat.h"
#include "object/entity_alive.h"

#include <algorithm>
#include "creature/ai/monsters/rats/rat_rules.h"

void RatBite::learn(const MotionID clip, const float distance)
{
    drop();
    m_strike.reset();
    IKinematicsAnimated* const motions = smart_cast<IKinematicsAnimated*>(m_rat.Visual());
    IKinematics* const model = smart_cast<IKinematics*>(m_rat.Visual());
    if (!motions || !model || !clip.valid())
        return;
    m_book = strike::book_of(m_rat.cNameVisual().c_str(), *model);
    m_strike = m_book->at(*motions, {.motion = clip, .distance = distance});
}

void RatBite::look(const BlendRef& playing, const CEntityAlive* const victim)
{
    if (!plain())
        return;
    // Its clip goes on with its poses alone.
    strike::ask_pose(m_rat);
    StrikeFollower::look(playing, {&*m_strike, 1}, m_rat, victim);
}

float RatBite::lands_within() const
{
    return plain() ? std::max(m_strike->lands_within(), g_rat->nearest_bite) : flt_max;
}

bool RatBite::lands(const strike::Strike& stroke, const CEntityAlive& victim)
{
    return victim.Position().distance_to(m_rat.Position()) <= stroke.row.distance && strike::reaches(m_rat, victim, m_found);
}

void RatBite::judged(
    const strike::Strike& stroke, const CEntityAlive& victim, const bool hits, const float nearest, const float share)
{
    strike::put_down(m_rat, stroke.row.motion, share, nearest, hits);
    if (hits)
        m_rat.bite(victim);
}
