// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/ai/stalker/ai_stalker.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "object/seats/Seat.h"
#include "creature/sight_action.h"
#include "creature/sight_manager.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_planner.h"
#include "creature/action_planner.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "object/seats/SeatOccupant.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrCore/Tuning.h"

// A stalker in a seat. His brain rests there, his hands are empty, and his body plays the motion of the seat.

namespace
{
// configs\engine\stalker.ltx
struct SitsData
{
    float sees_ahead; // the cosine of the angle from his body to whom he turns his head

    void Read(const Tuning::Section& in) { in(sees_ahead, "sees_ahead"); }
};
const Tuning::Table<SitsData> g_sits{"engine_stalker_sits"};
} // namespace

bool CAI_Stalker::can_sit() const
{
    return inherited::can_sit() && !wounded() && (sitting() || !animation().global_selector());
}

void CAI_Stalker::sat_down(Seat& seat)
{
    inherited::sat_down(seat);
    animation().global_selector(MakeDelegate<&CAI_Stalker::seat_motion>(this));
}

void CAI_Stalker::got_up(Seat& seat, const Fvector& feet, const Fvector& velocity)
{
    inherited::got_up(seat, feet, velocity);
    animation().global_selector(CStalkerAnimationManager::AnimationSelector());
    movement().m_head.current = movement().m_head.target = movement().m_body.current;
}

void CAI_Stalker::seat_pose_changed(Seat& seat)
{
    m_seat_pose = seat.pose(*smart_cast<IKinematicsAnimated*>(Visual()));
}

MotionID CAI_Stalker::seat_motion(bool& moves_body)
{
    moves_body = false;
    return m_seat_pose;
}

void CAI_Stalker::think_in_seat()
{
    // What the brain was at is ended, and it begins anew when he is out.
    if (brain().initialized())
        brain().finalize();
    // Neither that end nor a script gives him another pose, or something into his hands.
    animation().global_selector(MakeDelegate<&CAI_Stalker::seat_motion>(this));
    CObjectHandler::set_goal(MonsterSpace::eObjectActionIdle);

    const CEntityAlive* const enemy = memory().enemy().selected();
    if (enemy && Fvector(enemy->Position()).sub(Position()).normalize_safe().dotproduct(XFORM().k) > g_sits->sees_ahead)
        sight().setup(CSightAction(enemy));
    else
        sight().setup(CSightAction(SightManager::eSightTypeAnimationDirection));

    inherited::think_in_seat();
}

void CAI_Stalker::ride()
{
    inherited::ride();
    animation().update();
}
