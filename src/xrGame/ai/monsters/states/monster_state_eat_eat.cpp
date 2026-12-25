#include "StdAfx.h"
#include "ai/monsters/states/monster_state_eat_eat.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/ai_monster_shared_data.h"
#include "ai/monsters/ai_monster_utils.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/monster_corpse_manager.h"
#include "ai/monsters/monster_sound_defs.h"
#include "CharacterPhysicsSupport.h"
#include "Entity.h"
#include "entity_alive.h"
#include "GameObject.h"
#include "PHMovementControl.h"
#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"

void CStateMonsterEating::initialize()
{
    inherited::initialize();
    time_last_eat = 0;
}

void CStateMonsterEating::execute()
{
    if (!corpse || corpse != object->CorpseMan.get_corpse())
        return;

    object->set_action(ACT_EAT);
    object->set_state_sound(MonsterSound::eMonsterSoundEat);

    if (time_last_eat + u32(1000 / object->db().m_fEatFreq) < Device.dwTimeGlobal)
    {
        object->ChangeSatiety(object->db().m_fEatSlice);
        corpse->m_fFood -= object->db().m_fEatSliceWeight;
        time_last_eat = Device.dwTimeGlobal;
    }
}

bool CStateMonsterEating::check_start_conditions()
{
    corpse = const_cast<CEntityAlive*>(object->CorpseMan.get_corpse());
    VERIFY(corpse);

    Fvector nearest_bone_pos;
    if (corpse->m_pPhysicsShell == nullptr || !corpse->m_pPhysicsShell->isActive())
    {
        nearest_bone_pos = corpse->Position();
    }
    else
        nearest_bone_pos = object->character_physics_support()->movement()->PHCaptureGetNearestElemPos(corpse);

    const float dist = nearest_bone_pos.distance_to(object->Position());
    const float dist_to_corpse = object->db().m_fDistToCorpse;

    if (dist + 0.5f < dist_to_corpse)
        return true;
    return false;
}

bool CStateMonsterEating::check_completion()
{
    if (time_state_started + TIME_TO_EAT < time())
        return true;
    if (!corpse || corpse != object->CorpseMan.get_corpse())
        return true;

    Fvector nearest_bone_pos;
    if (corpse->m_pPhysicsShell == nullptr || !corpse->m_pPhysicsShell->isActive())
    {
        nearest_bone_pos = corpse->Position();
    }
    else
        nearest_bone_pos = object->character_physics_support()->movement()->PHCaptureGetNearestElemPos(corpse);

    const float dist = nearest_bone_pos.distance_to(object->Position());
    const float dist_to_corpse = object->db().m_fDistToCorpse;
    if (dist > dist_to_corpse + 0.5f)
        return true;

    return false;
}
