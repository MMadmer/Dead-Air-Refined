////////////////////////////////////////////////////////////////////////////
//	Module 		: base_monster_misc.cpp
//	Created 	: 26.05.2003
//  Modified 	: 26.05.2003
//	Author		: Serge Zhem
//	Description : Miscellanious functions for all the biting monsters
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/EntityCondition.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_corpse_memory.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "object/ai/perception/eye.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "xrEngine/ObjectRef.h"

////////////////////////////////////////////////////////////////////////////////////////////////////////
// Входные воздействия
// Зрение, слух, вероятность победы, выгодность противника
void CBaseMonster::UpdateMemory()
{
    // Whom the kin it saw around are after.
    if (!m_skip_transfer_enemy)
        for (IGameObject* kin : eye().kin())
            if (kin)
                EnemyMan.transfer_enemy(kin->cast_base_monster());
    eye().kin().clear();

    // Обновить память
    EnemyMemory.update();
    SoundMemory.UpdateHearing();
    CorpseMemory.update();
    HitMemory.update();

    // обновить менеджеры врагов и трупов
    EnemyMan.update();
    CorpseMan.update();

    // remove hit info from objects that are corpses

    hear_dangerous_sound = hear_interesting_sound = false;
    SoundElem se;

    if (SoundMemory.IsRememberSound())
    {
        SoundMemory.GetSound(se, hear_dangerous_sound);
        hear_interesting_sound = !hear_dangerous_sound;
    }

    // Setup is own additional flags
    m_bDamaged = ((conditions().GetHealth() < db().m_fDamagedThreshold) ? true : false);

    m_bAggressive = hear_dangerous_sound || (EnemyMan.get_enemies_count() > 0) || HitMemory.is_hit();
}
