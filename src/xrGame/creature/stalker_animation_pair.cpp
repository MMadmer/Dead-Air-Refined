////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_pair.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation pair
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_animation_manager_impl.h"
#include "xrCore/Animation/Motion.hpp"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/animation_movement_controller.h"
#include "alife/ai_trace.h"
#include "xrCore/Memory/Scratch.h"
#include "object/GameObject.h"
#include "object/seats/SeatOccupant.h"
#include "player/step_manager.h"
#include "xrCore/MotionFlags.h"

void CStalkerAnimationPair::play_global_animation(IKinematicsAnimated* skeleton_animated, PlayCallback callback,
    const u32& bone_part, const bool& use_animation_movement_control, const bool& local_animation, bool mix_animations)
{

    m_blend = {};
    for (u16 i = 0; i < MAX_PARTS; ++i)
    {
        if (!(bone_part & (1 << i)))
            continue;

        if (!m_blend)
        {
            const BlendRef blend =
                skeleton_animated->LL_PlayCycle(i, animation(), mix_animations ? TRUE : FALSE, callback, m_object);
            m_blend = blend;

            // The seat leads the body of one who sits.
            if (!m_object->sitting() &&
                (use_animation_movement_control || this->use_animation_movement_control(skeleton_animated, animation())))
            {
                m_object->create_anim_mov_ctrl(blend, m_target_matrix, local_animation);
            }
            else
            {
                if (m_object->animation_movement() && m_global_animation)
                    m_object->animation_movement()->stop();
            }
        }
        else
            skeleton_animated->LL_PlayCycle(i, animation(), mix_animations ? TRUE : FALSE, nullptr, nullptr);
    }
}

void CStalkerAnimationPair::leave_array()
{
    if (animation() == m_array_animation)
        return;
    m_array_animation.invalidate();
    m_array = nullptr;
}

void CStalkerAnimationPair::on_play(const u32& bone_part)
{
    m_actual = true;
    AiTrace::put(AiTrace::Event::Motion, m_object->ID(), animation().val(), bone_part, global_animation());

    // A clip of the whole body is heard only where step_params name it.
    if (m_step_dependence)
        m_object->CStepManager::on_animation_start(animation(), blend(), !global_animation());
}

void CStalkerAnimationPair::play(IKinematicsAnimated* skeleton_animated, PlayCallback callback,
    const bool& use_animation_movement_control, const bool& local_animation, const u32& bone_part, bool mix_animations)
{
    VERIFY(animation());
    if (actual())
        return;

    leave_array();
    if (global_animation())
        play_global_animation(
            skeleton_animated, callback, bone_part, use_animation_movement_control, local_animation, mix_animations);
    else
        m_blend = skeleton_animated->PlayCycle(animation(), TRUE, callback, m_object);
    on_play(bone_part);
}

void CStalkerAnimationPair::play(
    IKinematicsAnimated* skeleton_animated, PlayCallback callback, const u16 partition, const CycleStart& start)
{
    VERIFY(animation());
    VERIFY(!global_animation());
    if (actual())
        return;

    leave_array();
    // The legs carry the body again.
    if (m_step_dependence && m_object->animation_movement())
        m_object->animation_movement()->stop();
    m_blend = skeleton_animated->PlayCycle(partition, animation(), start, callback, m_object);
    on_play(all_bone_parts);
}

void CStalkerAnimationPair::select_animation(const ANIM_VECTOR& array, const ANIMATION_WEIGHTS* weights)
{
    if (!weights)
    {
        m_array_animation = ::Random.pick(array);
        VERIFY(m_array_animation);
        return;
    }

    float accumulator = 0.f;
    ANIMATION_WEIGHTS::const_iterator I = weights->begin(), B = I;
    ANIMATION_WEIGHTS::const_iterator E = weights->end();

    const size_t array_size = array.size();
    if (array_size < weights->size())
        E = B + array_size;

    for (; I != E; ++I)
        accumulator += *I;

    float chosen = ::Random.randF() * accumulator;
    accumulator = 0.f;
    for (I = B; I != E; ++I)
    {
        if ((accumulator + *I) >= chosen)
            break;

        accumulator += *I;
        continue;
    }

    VERIFY(I != E);
    VERIFY(u32(I - B) < array.size());
    m_array_animation = array[I - B];
    VERIFY(m_array_animation);
}

MotionID CStalkerAnimationPair::select(const ANIM_VECTOR& array, const ANIMATION_WEIGHTS* weights)
{
    VERIFY(!array.empty());

    if (m_array == &array)
    {
        VERIFY(animation());
        return (animation());
    }

    m_array = &array;
    select_animation(array, weights);
    return (m_array_animation);
}

void CStalkerAnimationPair::on_animation_end()
{
    make_inactual();
    m_blend = {};

    if (m_callbacks.empty())
        return;

    // A callback may add callbacks and remove them.
    const ScratchScope scratch;
    ScratchVector<CALLBACK_ID> callbacks(scratch);
    callbacks.append_range(m_callbacks);
    for (const CALLBACK_ID& callback : callbacks)
        callback();
}

void CStalkerAnimationPair::target_matrix(Fvector const& position, Fvector const& direction)
{
    m_target_matrix_impl.rotation(direction, Fvector().set(0.f, 1.f, 0.f));
    m_target_matrix_impl.c = position;
    m_target_matrix = &m_target_matrix_impl;
}

bool CStalkerAnimationPair::use_animation_movement_control(
    IKinematicsAnimated* skeleton_animated, MotionID const& motion_id) const
{
    CMotionDef* motion_def = skeleton_animated->LL_GetMotionDef(motion_id);
    VERIFY(motion_def);
    return ((motion_def->flags & esmRootMover) == esmRootMover);
}

void CStalkerAnimationPair::reset()
{

    m_animation.invalidate();
    m_blend = {};
    m_actual = true;
    m_array = nullptr;
    m_array_animation.invalidate();
}
