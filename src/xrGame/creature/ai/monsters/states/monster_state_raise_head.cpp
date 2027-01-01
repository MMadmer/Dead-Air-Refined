// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/states/monster_state_raise_head.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct HearingListens
{
    Ivector2 listens;
    void Read(const Tuning::Section& in)
    {
        in(listens, "listens", 0, 1000000);
    }
};
const Tuning::Table<HearingListens> g_hearing_listens{"engine_monster_hearing_listens"};
} // namespace

void CStateMonsterRaiseHead::initialize()
{
    inherited::initialize();
    m_listens_for = TTime(Random.randI(g_hearing_listens->listens.x, g_hearing_listens->listens.y));
    // The memory may lose the sound while the creature still listens.
    m_sound = object->SoundMemory.IsRememberSound() ? object->SoundMemory.GetSound().position :
                                                      Fvector().add(object->Position(), object->Direction());
}

void CStateMonsterRaiseHead::execute()
{
    object->set_action(ACT_LOOK_AROUND);
    object->dir().face_target(m_sound);
}
