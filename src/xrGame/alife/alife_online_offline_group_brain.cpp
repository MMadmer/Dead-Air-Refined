////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group_brain.cpp
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group brain class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_online_offline_group_brain.h"
#include "Common/object_broker.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include "alife/alife_monster_movement_manager.h"
#include "alife/alife_monster_detail_path_manager.h"
#include "base/movement_manager_space.h"
#include "alife/alife_smart_terrain_task.h"
#include "alife/xrServer_Object_Base.h"

CALifeOnlineOfflineGroupBrain::CALifeOnlineOfflineGroupBrain(object_type* object)
{
    VERIFY(object);
    m_object = object;

    m_movement_manager = xr_new<CALifeMonsterMovementManager>(object);
}

CALifeOnlineOfflineGroupBrain::~CALifeOnlineOfflineGroupBrain()
{
    xr_delete(m_movement_manager);
}

void CALifeOnlineOfflineGroupBrain::on_state_write(NET_Packet& packet) {}
void CALifeOnlineOfflineGroupBrain::on_state_read(NET_Packet& packet) {}

void CALifeOnlineOfflineGroupBrain::on_register() {}
void CALifeOnlineOfflineGroupBrain::on_unregister() {}
void CALifeOnlineOfflineGroupBrain::on_location_change() {}
void CALifeOnlineOfflineGroupBrain::update()
{
    CALifeSmartTerrainTask* const task = object().get_current_task();
    const bool idle = !task;
    if (idle && !m_idle)
        Msg("! group [%s] has no task and stays where it is", object().name_replace());
    m_idle = idle;
    if (idle)
        return;

    movement().path_type(MovementManager::ePathTypeGamePath);
    movement().detail().target(*task);
    movement().update();
}

void CALifeOnlineOfflineGroupBrain::on_switch_online() { movement().on_switch_online(); }
void CALifeOnlineOfflineGroupBrain::on_switch_offline() { movement().on_switch_offline(); }
