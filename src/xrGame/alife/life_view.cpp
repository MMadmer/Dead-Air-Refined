// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/life_view.h"

#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "base/ai_space.h"

namespace LifeView
{
namespace
{
World s_shown;
life::Index s_asked = life::none; // the region of AgeOfRegion
} // namespace

const World& Now() { return s_shown; }
void Show(World world) { s_shown = std::move(world); }

life::Time MomentOf(const u64 game_time)
{
    if (!s_shown)
        return life::never;
    const s64 since = s64(game_time) - s_shown.state->origin;
    return since > 0 ? life::Time(std::min<s64>(since / 1000, life::never - 1)) : 0;
}

life::Time Moment()
{
    const CALifeSimulator* const alife = s_shown ? ai().get_alife() : nullptr;
    return alife ? MomentOf(alife->time_manager().game_time()) : life::never;
}

u64 GameTimeOf(const life::Time moment) { return s_shown ? u64(s_shown.state->origin + s64(moment) * 1000) : 0; }

const life::Person* Person(const u16 object)
{
    if (!s_shown)
        return nullptr;
    const life::Index i = s_shown.state->person_of(object);
    return i == life::none ? nullptr : &s_shown.state->people[i];
}

const life::Company* Squad(const u16 object)
{
    if (!s_shown)
        return nullptr;
    const life::Index i = s_shown.state->company_of(object);
    return i == life::none ? nullptr : &s_shown.state->companies[i];
}

u16 Leader(const u16 squad)
{
    const life::Company* const company = Squad(squad);
    const life::Index leader = company ? life::read::leader(*s_shown.state, *company) : life::none;
    return leader == life::none ? u16(0xffff) : s_shown.state->people[leader].object;
}

life::Index Place(const u16 terrain) { return s_shown.map ? s_shown.map->place_of(terrain) : life::none; }

bool Truce(const u16 squad, const u16 other)
{
    if (!s_shown || s_shown.state->truces.empty())
        return false;
    const life::Company* const a = Squad(squad);
    const life::Company* const b = a ? Squad(other) : nullptr;
    return b && life::read::truce(*s_shown.state, a->key, b->key, Moment());
}

s32 Curve(const u32 which) { return s_shown ? life::read::curve(*s_shown.state, *s_shown.rules, which) : life::whole; }

s32 Supply(const u16 terrain, const u32 good)
{
    const life::Index place = s_shown && good < life::Limits::goods ? Place(terrain) : life::none;
    if (place == life::none)
        return life::whole;
    const auto& stores = s_shown.state->stores;
    const auto store = std::ranges::find(stores, place, &life::Store::place);
    return store == stores.end() ? life::whole : store->index[good];
}

s64 Age()
{
    if (!s_shown)
        return 0;
    const CALifeSimulator* const alife = ai().get_alife();
    return s_shown.state->clock.age(alife ? s64(alife->time_manager().game_time()) - s_shown.state->clock.start : 0);
}

AgeOfRegion::AgeOfRegion(const life::Index region) : m_before(s_asked) { s_asked = region; }
AgeOfRegion::~AgeOfRegion() { s_asked = m_before; }

s64 AgeAsked()
{
    if (!s_shown || s_asked == life::none)
        return Age();
    constexpr s64 thousandth = 86'400; // of a day, in milliseconds
    return s64(life::read::age(*s_shown.state, *s_shown.rules, s_asked)) * thousandth;
}
} // namespace LifeView
