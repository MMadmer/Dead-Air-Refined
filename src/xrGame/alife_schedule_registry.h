////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_schedule_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife schedule registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "safe_map_iterator.h"
#include "xrServer_Objects_ALife.h"
#include "ai_debug.h"
#include "ai_trace.h"
#include "alife_pace.h"
#include "xrEngine/profiler.h"

class CALifeScheduleRegistry
    : public CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeSchedulable, std::less<ALife::_OBJECT_ID>, false>
{
private:
    struct CUpdatePredicate
    {
        u32 m_count;
        u32 m_always; // so many are updated whatever they take, the rest while there is time
        float m_time_limit;
        mutable u32 m_current{};
        CTimer m_timer;

        CUpdatePredicate(u32 count, u32 always, float time_limit)
            : m_count(count), m_always(always), m_time_limit(time_limit)
        {
            m_timer.Start();
        }

        // On a fixed frame clock the wall clock decides nothing.
        bool time_over() const
        {
            return m_current >= m_always && !CTimerBase::FrameClockActive() &&
                m_timer.GetElapsed_sec() >= m_time_limit;
        }

        IC bool operator()(_iterator& i, u64 cycle_count, bool) const
        {
            if ((*i).second->m_schedule_counter == cycle_count)
                return (false);

            if (m_current >= m_count || time_over())
                return (false);

            ++m_current;
            (*i).second->m_schedule_counter = cycle_count;

            return (true);
        }

        IC void operator()(_iterator& i, u64 cycle_count) const
        {
            START_PROFILE("ALife/scheduled/update")
            const AiTrace::Update update((*i).first, AiTrace::Work::Offline);
            if (AiTrace::tracing())
            {
                const auto* object = smart_cast<const CSE_ALifeDynamicObject*>((*i).second);
                AiTrace::put(AiTrace::Event::ALifeUpdate, (*i).first, object->m_tGraphID, object->m_tNodeID);
            }
            (*i).second->update();
            STOP_PROFILE
        }
    };

protected:
    using inherited = CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeSchedulable, std::less<ALife::_OBJECT_ID>, false>;

protected:
    u32 m_objects_per_update; // in a sixtieth of a second
    CALifePace m_pace;

public:
    IC CALifeScheduleRegistry();
    ~CALifeScheduleRegistry() override;
    void add(CSE_ALifeDynamicObject* object);
    void remove(CSE_ALifeDynamicObject* object, bool no_assert = false);
    IC void update();
    IC CSE_ALifeSchedulable* object(const ALife::_OBJECT_ID& id, bool no_assert = false) const;
    IC const u32& objects_per_update() const;
    IC void objects_per_update(const u32& objects_per_update);
};

#include "alife_schedule_registry_inline.h"
