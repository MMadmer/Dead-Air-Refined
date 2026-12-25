////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_schedule_registry_inline.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife schedule registry inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_pace.h"
#include "safe_map_iterator.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

IC CALifeScheduleRegistry::CALifeScheduleRegistry() { m_objects_per_update = 1; }
IC const u32& CALifeScheduleRegistry::objects_per_update() const { return (m_objects_per_update); }
IC void CALifeScheduleRegistry::objects_per_update(const u32& objects_per_update)
{
    m_objects_per_update = objects_per_update;
}

IC void CALifeScheduleRegistry::update()
{
    const u32 due = m_pace.due(Device.dwTimeGlobal, m_objects_per_update, u32(objects().size()));
    if (!due)
        return;

    // Behind the loading screen and on a fixed frame clock the wall clock decides nothing.
    const bool limited = !Device.dwPrecacheFrame && !CTimerBase::FrameClockActive();
    const float time_limit =
        limited ? m_max_process_time * CALifePace::stretch(due, m_objects_per_update) : flt_max;
    m_pace.done(inherited::update(CUpdatePredicate(due, time_limit, m_costs), false));
}

IC CSE_ALifeSchedulable* CALifeScheduleRegistry::object(const ALife::_OBJECT_ID& id, bool no_assert) const
{
    _const_iterator I = objects().find(id);
    if (I == objects().end())
    {
        THROW2(no_assert, "The spesified object hasn't been found in the schedule registry!");
        return (nullptr);
    }
    return ((*I).second);
}
