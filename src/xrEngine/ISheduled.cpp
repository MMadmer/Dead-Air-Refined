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

#ifdef DEBUG
void SchedulerData::check_turn(const ISheduled& owner)
{
    if (dbg_update_shedule == Device.dwFrame)
    {
        const auto object = smart_cast<const IGameObject*>(&owner);
        xrDebug::Fatal(DEBUG_INFO, "'shedule_Update' called twice per frame for %s", object ? object->cName().c_str() : "unknown");
    }
    dbg_update_shedule = Device.dwFrame;
}
#endif
