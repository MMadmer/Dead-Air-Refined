#include "stdafx.h"
#include "xrSheduler.h"
#include "xr_object.h"

u32 SchedulerData::Period(const float scale) const
{
    const u32 shortest = _max(30u, t_min);
    const u32 longest = _max(shortest, (1000 + t_max) / 2);
    const float place = scale > 0.f ? _min(scale, 1.f) : 0.f;
    return shortest + u32(float(longest - shortest) * place);
}

ScheduledBase::~ScheduledBase() { shedule_unregister(); }

void ScheduledBase::shedule_register() { Engine.Sheduler.Register(this); }
void ScheduledBase::shedule_unregister() { Engine.Sheduler.Unregister(this); }

void ScheduledBase::shedule_Update(u32 dt)
{
#ifdef DEBUG
    if (shedule.dbg_update_shedule == Device.dwFrame)
    {
        const auto object = smart_cast<IGameObject*>(this);
        xrDebug::Fatal(DEBUG_INFO, "'shedule_Update' called twice per frame for %s", object ? object->cName().c_str() : "unknown");
    }
    shedule.dbg_update_shedule = Device.dwFrame;
#endif
}
