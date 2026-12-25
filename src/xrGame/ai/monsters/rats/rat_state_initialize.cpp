#include "pch_script.h"
#include "ai/monsters/rats/ai_rat.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/game_graph.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "movement_manager.h"
#include "ai_monster_space.h"
#include "CustomMonster.h"
#include "GameObject.h"
#include "xrEngine/Feel_Touch.h"

#include "ai/monsters/rats/ai_rat_impl.h"

void CAI_Rat::init_state_under_fire()
{
    if (!switch_if_enemy() && get_if_dw_time() && m_tLastSound.dwTime >= m_dwLastUpdateTime)
    {
        Fvector tTemp;
        tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
        tTemp.normalize_safe();
        tTemp.mul(m_fUnderFireDistance);
        m_tSpawnPosition.add(Position(), tTemp);
    }
    m_tGoalDir = m_tSpawnPosition;
}

void CAI_Rat::init_free_recoil()
{
    m_dwLostRecoilTime = Device.dwTimeGlobal;
    m_tRecoilPosition = m_tLastSound.tSavedPosition;
    if (!switch_if_enemy() && !switch_if_time())
    {
        Fvector tTemp;
        tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
        tTemp.normalize_safe();
        tTemp.mul(m_fUnderFireDistance);
        m_tSpawnPosition.add(Position(), tTemp);
    }
}

void CAI_Rat::init_free_active()
{
    if (bfCheckIfGoalChanged())
    {
        if (Position().distance_to(m_home_position) > m_fMaxHomeRadius)
            m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;
        vfChooseNewSpeed();
    }
}
