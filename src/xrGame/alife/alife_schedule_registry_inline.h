////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_schedule_registry_inline.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife schedule registry inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/alife_pace.h"
#include "base/safe_map_iterator.h"
#include "base/alife_space.h"
#include "alife/xrServer_Objects_ALife.h"

#include <algorithm>

IC CALifeScheduleRegistry::CALifeScheduleRegistry() { m_objects_per_update = 1; }
IC const u32& CALifeScheduleRegistry::objects_per_update() const { return (m_objects_per_update); }
IC void CALifeScheduleRegistry::objects_per_update(const u32& objects_per_update)
{
    m_objects_per_update = objects_per_update;
}

IC void CALifeScheduleRegistry::update()
{
    const u32 now = Device.dwTimeGlobal, all = u32(objects().size());
    m_round_due = std::min(m_round_due + u64(now - m_round_time) * all, u64(all) * 1000);
    m_round_time = now;
    const u32 due = std::min(m_pace.due(now, m_objects_per_update, all), u32(m_round_due / 1000));
    if (!due)
        return;

    // Behind the loading screen and on a fixed frame clock the wall clock decides nothing.
    const bool limited = !Device.dwPrecacheFrame && !CTimerBase::FrameClockActive();
    const float time_limit =
        limited ? m_max_process_time * CALifePace::stretch(due, m_objects_per_update) : flt_max;
    const u32 done = inherited::update(CUpdatePredicate(due, time_limit, m_costs), false);
    m_pace.done(done);
    m_round_due -= std::min(m_round_due, u64(done) * 1000);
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
