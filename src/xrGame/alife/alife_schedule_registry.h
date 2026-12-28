////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_schedule_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife schedule registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/safe_map_iterator.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/ai_trace.h"
#include "base/alife_pace.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"

class CALifeScheduleRegistry
    : public CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeSchedulable, std::less<ALife::_OBJECT_ID>, false>
{
private:
    struct CUpdatePredicate
    {
        u32 m_count;
        float m_time_limit;
        CALifeCosts& m_costs;
        mutable u32 m_current{};
        CTimer m_timer;

        CUpdatePredicate(u32 count, float time_limit, CALifeCosts& costs)
            : m_count(count), m_time_limit(time_limit), m_costs(costs)
        {
            m_timer.Start();
        }

        IC bool operator()(_iterator& i, u64 cycle_count, bool) const
        {
            if ((*i).second->m_schedule_counter == cycle_count)
                return (false);

            // The first object is updated whatever it takes.
            if (m_current >= m_count ||
                (m_current && !m_costs.fits((*i).second->base()->m_tClassID, m_timer.GetElapsed_sec(), m_time_limit)))
            {
                return (false);
            }

            ++m_current;
            (*i).second->m_schedule_counter = cycle_count;

            return (true);
        }

        IC void operator()(_iterator& i, u64 cycle_count) const
        {
            const AiTrace::Update update((*i).first, AiTrace::Work::Offline);
            if (AiTrace::tracing())
            {
                const auto* object = smart_cast<const CSE_ALifeDynamicObject*>((*i).second);
                AiTrace::put(AiTrace::Event::ALifeUpdate, (*i).first, object->m_tGraphID, object->m_tNodeID);
            }
            const CLASS_ID class_id = (*i).second->base()->m_tClassID;
            const float started = m_timer.GetElapsed_sec();
            (*i).second->update();
            m_costs.took(class_id, m_timer.GetElapsed_sec() - started);
        }
    };

protected:
    using inherited = CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeSchedulable, std::less<ALife::_OBJECT_ID>, false>;

protected:
    u32 m_objects_per_update; // in a sixtieth of a second
    CALifePace m_pace;
    CALifeCosts m_costs;
    // Few are left in it: who has a mind of his own, and the squads scripts lead. None of them is due twice a second,
    // however few they are; in thousandths of an object.
    u64 m_round_due{};
    u32 m_round_time{};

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

#include "alife/alife_schedule_registry_inline.h"
