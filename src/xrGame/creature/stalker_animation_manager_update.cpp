////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_manager_update.cpp
//	Created 	: 25.02.2003
//  Modified 	: 13.12.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager update cycle
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_animation_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_animation_script.h"
#include "creature/stalker_movement_manager_base.h"

/*IC*/ void CStalkerAnimationManager::play_delayed_callbacks() // XXX: can't compile Release because of "inline"
{
    if (m_call_script_callback)
    {
        m_call_script_callback = false;
        object().callback(GameObject::eScriptAnimation)();
        return;
    }

    if (m_call_global_callback)
    {
        m_call_global_callback = false;
        if (m_global_callback)
            m_global_callback();
        return;
    }
}

IC bool CStalkerAnimationManager::script_callback() const
{
    if (script_animations().empty())
        return (false);

    return (object().callback(GameObject::eScriptAnimation));
}

IC bool CStalkerAnimationManager::need_update() const
{
    if (script_callback())
        return (true);

    return (non_script_need_update());
}

IC void CStalkerAnimationManager::update_tracks()
{
    if (!need_update())
        return;

    m_skeleton_animated->UpdateTracks();
}

IC void CStalkerAnimationManager::play_script_impl()
{
    settle_bone_turns();
    global().reset();
    torso().reset();
    leave_legs();

    const CStalkerAnimationScript& selected = assign_script_animation();
    script().animation(selected.animation());
    if (selected.use_movement_controller())
    {
        script().target_matrix(selected.transform(object()));
        if (m_start_new_script_animation)
        {
            m_start_new_script_animation = false;
            if (selected.has_transform() && object().animation_movement())
                object().destroy_anim_mov_ctrl();
        }
    }

    script().play(m_skeleton_animated, script_play_callback, selected.use_movement_controller(),
        selected.local_animation(), m_script_bone_part_mask);

    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}

bool CStalkerAnimationManager::play_script()
{
    if (script_animations().empty())
    {
        m_start_new_script_animation = false;
        script().reset();
        return (false);
    }

    play_script_impl();

    return (true);
}

IC void CStalkerAnimationManager::play_global_impl(const MotionID& animation, bool const& animation_movement_controller)
{
    torso().reset();
    leave_legs();

    global().animation(animation);
    global().play(
        m_skeleton_animated, global_play_callback, animation_movement_controller, true, m_script_bone_part_mask, true);

    if (m_global_modifier)
        m_global_modifier(global().blend().get());

    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}

bool CStalkerAnimationManager::play_global()
{
    bool animation_movement_controller = false;
    const MotionID& global_animation = assign_global_animation(animation_movement_controller);
    if (!global_animation)
    {
        settle_bone_turns();
        global().reset();
        return (false);
    }

    play_global_impl(global_animation, animation_movement_controller);
    if (m_bone_turns_weigh_by != poses::LayerWeight::Constant)
        renew_bone_turns();

    return (true);
}

IC void CStalkerAnimationManager::play_head()
{
    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}

IC void CStalkerAnimationManager::play_torso()
{
    torso().animation(assign_torso_animation());
    torso().play(m_skeleton_animated, torso_play_callback, false, false);
}

void CStalkerAnimationManager::update_impl()
{
    if (!object().g_Alive())
        return;

    update_tracks();
    play_delayed_callbacks();

    if (play_script())
        return;

    if (play_global())
        return;

    play_head();
    play_torso();
    play_legs();

    lead_torso();
    pace_reload();
}

void CStalkerAnimationManager::update()
{
    try
    {
        update_impl();
    }
    catch (...)
    {
        Msg("! error in stalker with visual %s and ID %u", object().cNameVisual().c_str(), object().ID());
        /* avo: prevent game from crashing */
        head().reset();
        torso().reset();
        leave_legs();
        global().reset();
        return;
        // throw;
        /* avo: end */
    }
}
