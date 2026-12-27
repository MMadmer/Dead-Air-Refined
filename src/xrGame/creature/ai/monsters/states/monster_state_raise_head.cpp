// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/states/monster_state_raise_head.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "object/GameObject.h"

namespace
{
constexpr s32 least_time = 3000, greatest_time = 5000; // ms
} // namespace

void CStateMonsterRaiseHead::initialize()
{
    inherited::initialize();
    m_listens_for = TTime(Random.randI(least_time, greatest_time));
    // The memory may lose the sound while the creature still listens.
    m_sound = object->SoundMemory.IsRememberSound() ? object->SoundMemory.GetSound().position :
                                                      Fvector().add(object->Position(), object->Direction());
}

void CStateMonsterRaiseHead::execute()
{
    object->set_action(ACT_LOOK_AROUND);
    object->dir().face_target(m_sound);
}
