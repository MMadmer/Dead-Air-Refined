// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "State.h"

namespace life
{
const DayTable::Band& DayTable::at(const u32 now) const
{
    for (const Band& band : bands)
        if (band.from <= band.to ? now >= band.from && now < band.to : now >= band.from || now < band.to)
            return band;
    return bands.front();
}

u8 Rules::step_of(const u32 rank) const
{
    u8 step = 0;
    for (u8 i = 1; i < steps.size(); ++i)
        if (rank >= steps[i].from)
            step = i;
    return step;
}

u8 Rules::outing(const OutingKind kind) const
{
    for (size_t i = 0; i < outings.size(); ++i)
        if (outings[i].kind == kind)
            return u8(i);
    return none8;
}

u8 Rules::community_named(const pcstr name) const
{
    for (size_t i = 0; i < communities.size(); ++i)
        if (name && communities[i].name == name)
            return u8(i);
    return none8;
}

u8 Rules::family_named(const pcstr name) const
{
    for (size_t i = 0; i < families.size(); ++i)
        if (name && families[i].name == name)
            return u8(i);
    return none8;
}

void Rules::settle(xr_vector<xr_string>& faults)
{
    const auto cut = [&](auto& table, const size_t most, const pcstr what) {
        if (table.size() <= most)
            return;
        string128 text;
        xr_sprintf(text, "%zu rows of %s are too many, %zu are taken", table.size(), what, most);
        faults.emplace_back(text);
        table.resize(most);
    };
    cut(communities, Limits::communities, "communities");
    cut(families, Limits::families, "families");
    cut(callings, Limits::callings, "callings");
    cut(activities, Limits::activities, "activities");
    cut(outings, Limits::outings, "outings");
    cut(goods, Limits::goods, "goods");
    cut(squads, none8, "squads");
    cut(dreams, none8, "dreams");
    cut(origins, none8, "origins");
    cut(days, none8, "days");
    cut(hazards, none8, "hazards");

    pairs.resize(communities.size() * communities.size());
    for (size_t i = 0; i < communities.size(); ++i)
        pairs[i * communities.size() + i].kind = PairKind::Own;
    steps.resize(Limits::steps);
    for (size_t i = 1; i < steps.size(); ++i)
        steps[i].from = std::max<u16>(steps[i].from, steps[i - 1].from + 1);
    news.resize(size_t(EntryKind::Count));
    if (texts.empty())
        texts.emplace_back(); // the index 0 says nothing

    // Whoever looks for a row of these finds one.
    if (activities.empty())
    {
        Activity stands;
        stands.seats = ~0u;
        activities.push_back(std::move(stands));
        faults.emplace_back("no occupation is written: everybody stands");
    }
    for (Activity& activity : activities)
    {
        activity.least = std::max<Time>(activity.least, minute);
        activity.most = std::max(activity.most, activity.least);
    }
    for (Outing& row : outings)
    {
        row.least = std::max<u8>(row.least, 1);
        row.most = std::max(row.most, row.least);
        row.stay_least = std::max<Time>(row.stay_least, minute);
        row.stay_most = std::max(row.stay_most, row.stay_least);
    }
    if (days.empty())
        days.emplace_back();
    for (DayTable& table : days)
    {
        if (!table.bands.empty())
            continue;
        DayTable::Band& band = table.bands.emplace_back();
        std::ranges::fill(band.weights, whole);
        band.outing = whole;
    }
    for (Community& community : communities)
    {
        if (community.day >= days.size())
            community.day = 0;
        community.least = std::max<u8>(community.least, 1);
        community.most = std::max(community.most, community.least);
        if (community.turns_into != none8 && community.turns_into >= communities.size())
            community.turns_into = none8;
    }
    for (Calling& calling : callings)
        if (calling.day != none8 && calling.day >= days.size())
            calling.day = none8;
    for (s32& period : needs_period)
        period = std::max(period, s32(hour));
    limit.pace = std::max(limit.pace, 1);
    limit.round = std::max<Time>(limit.round, 1);
    for (Family& family : families)
        family.hungry_after = std::max<Time>(family.hungry_after, hour);

    if (FactionMeasures& wars = measures.factions; wars.gathers < wars.gathers_least)
    {
        wars.gathers = wars.gathers_least;
        faults.emplace_back("no less is gathered for an assault than is enough for it");
    }
}
} // namespace life
