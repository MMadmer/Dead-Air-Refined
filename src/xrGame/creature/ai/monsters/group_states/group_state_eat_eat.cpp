#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_eat_eat.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "creature/ai/monsters/states/monster_meal.h"

void CStateGroupEating::initialize()
{
    inherited::initialize();
    time_last_eat = 0;
}

void CStateGroupEating::execute()
{
    if (!corpse || corpse != object->EatedCorpse)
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

bool CStateGroupEating::check_start_conditions()
{
    corpse = const_cast<CEntityAlive*>(object->EatedCorpse.get());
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

    if (dist + g_monster_meal->reach_slack < dist_to_corpse)
        return true;
    return false;
}

bool CStateGroupEating::check_completion()
{
    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive())
    {
        const CEntity* squad_leader = squad->GetLeader();
        if (squad_leader && object != squad_leader)
        {
            if (object->Position().distance_to(squad_leader->Position()) < g_pack_meal->leader_within)
            {
                scenes.choose(PackScenes::Growl);
                return true;
            }
        }
    }
    if (time_state_started + g_monster_meal->eats_for < time())
        return true;
    if (!corpse || corpse != object->EatedCorpse)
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
    if (dist > dist_to_corpse + g_monster_meal->reach_slack)
        return true;

    return false;
}
