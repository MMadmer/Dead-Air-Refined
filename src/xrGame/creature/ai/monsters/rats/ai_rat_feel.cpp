////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_rat_feel.cpp
//	Created 	: 23.07.2002
//  Modified 	: 07.11.2002
//	Author		: Dmitriy Iassenev
//	Description : Visibility and look for monster "Rat"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/monsters/rats/ai_rat.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "xrSound/SoundTypes.h"
#include "object/ai/perception/eye.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "xrEngine/ObjectRef.h"

Perception::Notice CAI_Rat::eye_notices(IGameObject& object)
{
    const CEntityAlive* creature = object.cast_entity_alive();
    const bool matters = creature && (creature->g_Team() != g_Team() || !creature->g_Alive());
    return matters ? Perception::Notice::Look : Perception::Notice::Nothing;
}

void CAI_Rat::feel_sound_new(IGameObject* who, int eType, const CSound_UserDataPtr& user_data,
    const Fvector& position, float power)
{
    if (!g_Alive())
        return;

    if ((eType & SOUND_TYPE_WEAPON_SHOOTING) == SOUND_TYPE_WEAPON_SHOOTING)
        power = 1.f;

    if (power >= m_fSoundThreshold)
    {
        if ((this != who) && ((m_tLastSound.dwTime <= m_dwLastUpdateTime) || (m_tLastSound.fPower <= power)))
        {
            m_tLastSound.eSoundType = ESoundTypes(eType);
            m_tLastSound.dwTime = Device.dwTimeGlobal;
            m_tLastSound.fPower = power;
            m_tLastSound.tSavedPosition = position;
            m_tLastSound.tpEntity = smart_cast<CEntityAlive*>(who);
            if ((eType & SOUND_TYPE_MONSTER_DYING) == SOUND_TYPE_MONSTER_DYING)
                m_fMorale += m_fMoraleDeathQuant;
            else if (((eType & SOUND_TYPE_WEAPON_SHOOTING) == SOUND_TYPE_WEAPON_SHOOTING) &&
                !memory().enemy().selected())
                m_fMorale += m_fMoraleFearQuant; /// fDistance;
            else if ((eType & SOUND_TYPE_MONSTER_ATTACKING) == SOUND_TYPE_MONSTER_ATTACKING)
                m_fMorale += m_fMoraleSuccessAttackQuant; /// fDistance;
        }
    }

    inherited::feel_sound_new(who, eType, user_data, position, power);
}

bool CAI_Rat::feel_touch_on_contact(IGameObject* O) { return (inherited::feel_touch_on_contact(O)); }
