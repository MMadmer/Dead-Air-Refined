// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

namespace life::zone
{
s32 age(const Life& life) { return read::age(life.s, life.r, none); }
s32 age(const Life& life, const Index region) { return read::age(life.s, life.r, region); }
s32 curve(const Life& life, const u32 which) { return read::curve(life.s, life.r, which); }

void mark(Life& life, const Index region, const s32 thousandths)
{
    if (region >= life.s.regions.size() || !thousandths)
        return;
    // What makes a region worse goes at the pace of the Zone's own clock and stands with it; what is done against the
    // decline counts in full at any speed (LIFE.md, 12).
    const s32 step = thousandths > 0 ? part(thousandths, std::min(life.s.clock.speed, whole)) : thousandths;
    const s32 most = life.r.zone.mark_most * whole;
    RegionState& state = life.s.regions[region];
    const s32 left = fallen(state.mark, since(life.s.now, state.marked), life.r.zone.mark_half);
    state.mark = std::clamp(left + step, -most, most);
    state.marked = life.s.now;
}

void compose(Life& life)
{
    for (RegionState& state : life.s.regions)
    {
        state.mark = 0;
        state.marked = life.s.now;
    }
}
} // namespace life::zone
