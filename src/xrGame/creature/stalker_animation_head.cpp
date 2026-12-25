////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_head.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager : head animations
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/sound_player.h"
#include "creature/stalker_animation_data.h"
#include "creature/ai/ai_monsters_anims.h"
#include "creature/CustomMonster.h"
#include "object/Screen.h"
#include "creature/stalker_animation_pair.h"
#include "xrUICore/Windows/UIWindow.h"

void CStalkerAnimationManager::head_play_callback(CBlend* blend)
{
    CAI_Stalker* object = (CAI_Stalker*)blend->CallbackParam;
    VERIFY(object);

    CStalkerAnimationPair& pair = object->animation().head();
    pair.on_animation_end();
}

MotionID CStalkerAnimationManager::assign_head_animation()
{
    const ANIM_VECTOR& animations = m_data_storage->m_head_animations.A;

    if (screen::is_heard(*m_object))
        return (animations[1]);

    CSoundPlayer& sound = object().sound();
    if (!sound.active_sound_count(true))
        return (animations[0]);

    if (!sound.active_sound_type((u32)StalkerSpace::eStalkerSoundMaskMovingInDanger))
        return (animations[1]);

    return (animations[0]);
}
