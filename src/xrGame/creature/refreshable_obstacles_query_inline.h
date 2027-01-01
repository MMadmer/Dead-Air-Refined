////////////////////////////////////////////////////////////////////////////
//	Module 		: refreshable_obstacles_query_inline .h
//	Created 	: 16.05.2007
//  Modified 	: 16.05.2007
//	Author		: Dmitriy Iassenev
//	Description : refreshable obstacles query inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "xrEngine/device.h"

IC refreshable_obstacles_query::refreshable_obstacles_query() { m_last_update_time = 0; }
IC const float& refreshable_obstacles_query::refresh_radius()
{
    if (Device.dwTimeGlobal < (g_movement_tuning->obstacles_near + g_movement_tuning->obstacles_far_after))
        return (g_movement_tuning->obstacles_near);

    m_last_update_time = Device.dwTimeGlobal;
    return (g_movement_tuning->obstacles_far);
}
