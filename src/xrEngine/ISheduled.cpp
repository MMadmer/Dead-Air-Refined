#include "stdafx.h"
#include "xrSheduler.h"
#include "xr_object.h"
#include "ObjectTurns.h"

SchedulerData::SchedulerData() : t_min(g_object_turns->shortest), t_max(g_object_turns->longest) {}

u32 SchedulerData::Period(const float scale) const
{
    const u32 shortest = _max(g_object_turns->least_shortest, t_min);
    const u32 longest = _max(shortest, (g_object_turns->mean_with + t_max) / 2);
    const float place = scale > 0.f ? _min(scale, 1.f) : 0.f;
    return shortest + u32(float(longest - shortest) * place);
}
