////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_rat_animations.cpp
//	Created 	: 21.06.2002
//  Modified 	: 06.11.2002
//	Author		: Dmitriy Iassenev
//	Description : Animations, Bone transformations and Sounds for monster "Rat"
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/monsters/rats/ai_rat.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/animation_blend.h"
#include "creature/movement_manager.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct RatMotions
{
    std::array<shared_str, 2> death;
    std::array<shared_str, 3> attack;
    std::array<shared_str, 2> idle;
    shared_str turn_left, turn_right, walk, run, run_attack;
    float turns_from, stands_below;
    void Read(const Tuning::Section& in)
    {
        in(death, "death");
        in(attack, "attack");
        in(idle, "idle");
        in(turn_left, "turn_left");
        in(turn_right, "turn_right");
        in(walk, "walk");
        in(run, "run");
        in(run_attack, "run_attack");
        in(turns_from, "turns_from");
        in(stands_below, "stands_below");
    }
};
const Tuning::Table<RatMotions> g_rat_motions{"engine_rat_motions"};
} // namespace

// animations
void CAI_Rat::load_animations()
{
    IKinematicsAnimated* tpVisualObject = smart_cast<IKinematicsAnimated*>(Visual());

    // loading normal animations
    const RatMotions& names = *g_rat_motions;
    m_tRatAnimations.tNormal.tGlobal.tpaDeath[0] = tpVisualObject->ID_Cycle(names.death[0].c_str());
    m_tRatAnimations.tNormal.tGlobal.tpaDeath[1] = tpVisualObject->ID_Cycle(names.death[1].c_str());

    m_tRatAnimations.tNormal.tGlobal.tpaAttack[0] = tpVisualObject->ID_Cycle(names.attack[0].c_str());
    m_tRatAnimations.tNormal.tGlobal.tpaAttack[1] = tpVisualObject->ID_Cycle(names.attack[1].c_str());
    m_tRatAnimations.tNormal.tGlobal.tpaAttack[2] = tpVisualObject->ID_Cycle(names.attack[2].c_str());

    m_tRatAnimations.tNormal.tGlobal.tpaIdle[0] = tpVisualObject->ID_Cycle(names.idle[0].c_str());
    m_tRatAnimations.tNormal.tGlobal.tpaIdle[1] = tpVisualObject->ID_Cycle(names.idle[1].c_str());

    m_tRatAnimations.tNormal.tGlobal.tpTurnLeft = tpVisualObject->ID_Cycle(names.turn_left.c_str());
    m_tRatAnimations.tNormal.tGlobal.tpTurnRight = tpVisualObject->ID_Cycle(names.turn_right.c_str());

    m_tRatAnimations.tNormal.tGlobal.tWalk.Create(tpVisualObject, names.walk.c_str());

    m_tRatAnimations.tNormal.tGlobal.tRun.Create(tpVisualObject, names.run.c_str());
    m_tRatAnimations.tNormal.tGlobal.tRunAttack = tpVisualObject->ID_Cycle(names.run_attack.c_str());

    tpVisualObject->PlayCycle(m_tRatAnimations.tNormal.tGlobal.tpaIdle[0]);
}

void CAI_Rat::SelectAnimation(const Fvector& /**_view**/, const Fvector& /**_move**/, float /**speed**/)
{
    IKinematicsAnimated* tpVisualObject = smart_cast<IKinematicsAnimated*>(Visual());
    MotionID tpGlobalAnimation;

    if (!g_Alive())
    {
        for (int i = 0; i < 2; ++i)
        {
            if (m_tRatAnimations.tNormal.tGlobal.tpaDeath[i] == m_tpCurrentGlobalAnimation)
            {
                tpGlobalAnimation = m_tpCurrentGlobalAnimation;
                break;
            }
        }
        if (!tpGlobalAnimation)
        {
            if (m_tpCurrentGlobalAnimation == m_tRatAnimations.tNormal.tGlobal.tpaIdle[1])
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpaDeath[0];
            else
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpaDeath[::Random.randI(0, 2)];
        }
    }
    else
    {
        if (m_bFiring)
            tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpaAttack[2];
        else if (angle_difference(movement().m_body.target.yaw, movement().m_body.current.yaw) <=
            deg2rad(g_rat_motions->turns_from))
            if (m_fSpeed < g_rat_motions->stands_below)
            {
                if (m_bStanding)
                    tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpaIdle[1];
                else
                    tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpaIdle[0];
            }
            else if (_abs(m_fSpeed - m_fAttackSpeed) < EPS_L)
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tRunAttack;
            else if (_abs(m_fSpeed - m_fMaxSpeed) < EPS_L)
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tRun.fwd;
            else
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tWalk.fwd;
        else
        {
            if (left_angle(-movement().m_body.target.yaw, -movement().m_body.current.yaw))
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpTurnLeft;
            else
                tpGlobalAnimation = m_tRatAnimations.tNormal.tGlobal.tpTurnRight;
        }
    }

    // A bite is made anew as long as it attacks, or it would hurt out of a pose that stands still.
    const bool again = tpGlobalAnimation == m_tRatAnimations.tNormal.tGlobal.tpaAttack[2] && m_played &&
        m_played->stop_at_end && m_played->timeCurrent >= m_played->last();
    if (tpGlobalAnimation != m_tpCurrentGlobalAnimation || again)
        m_played = tpVisualObject->PlayCycle(m_tpCurrentGlobalAnimation = tpGlobalAnimation);
}
