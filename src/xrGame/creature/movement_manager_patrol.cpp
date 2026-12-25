////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager_patrol.cpp
//	Created 	: 03.12.2003
//  Modified 	: 03.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager for patrol paths
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/movement_manager.h"
#include "creature/patrol_path_manager.h"
#include "level/level_path_manager.h"
#include "creature/detail_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/CustomMonster.h"
#include "creature/ground_route.h"
#include "base/mt_config.h"
#include "object/GameObject.h"

void CMovementManager::process_patrol_path()
{
    if (!level_path().actual() && (m_path_state > ePathStateBuildLevelPath))
        m_path_state = ePathStateBuildLevelPath;

    if (!patrol().actual() && (m_path_state > ePathStateSelectPatrolPoint))
    {
        m_path_state = ePathStateSelectPatrolPoint;
    }

    switch (m_path_state)
    {
    case ePathStateSelectPatrolPoint:
    {
        patrol().select_point(object().Position(), level_path().m_dest_vertex_id);
        if (patrol().failed())
            break;

        if (patrol().completed())
        {
            m_path_state = ePathStatePathCompleted;
            break;
        }

        m_path_state = ePathStateBuildLevelPath;
        [[fallthrough]];
    }
    case ePathStateBuildLevelPath:
    {
        route().seek({object().ai_location().level_vertex_id(), level_dest_vertex_id(), patrol().extrapolate_path(),
                         patrol().destination_position()},
            !can_use_distributed_computations(mtLevelPath));
        break;
    }
    case ePathStateContinueLevelPath:
    {
        begin_crossing();
        break;
    }
    case ePathStateBuildDetailPath:
    {
        route().go_on(!can_use_distributed_computations(mtDetailPath));
        break;
    }
    case ePathStatePathVerification:
    {
        if (!patrol().actual())
        {
            m_path_state = ePathStateSelectPatrolPoint;
        }
        else if (!level_path().actual())
            m_path_state = ePathStateBuildLevelPath;
        else if (!detail().actual())
            m_path_state = ePathStateBuildLevelPath;
        else if (detail().completed(object().Position(), !detail().state_patrol_path()))
        {
            m_path_state = ePathStateContinueLevelPath;
            if (level_path().completed())
            {
                m_path_state = ePathStateSelectPatrolPoint;
                if (patrol().completed())
                    m_path_state = ePathStatePathCompleted;
            }
        }
        break;
    }
    case ePathStatePathCompleted:
    {
        if (!patrol().actual())
        {
            m_path_state = ePathStateSelectPatrolPoint;
        }
        break;
    }
    default: NODEFAULT;
    }
}
