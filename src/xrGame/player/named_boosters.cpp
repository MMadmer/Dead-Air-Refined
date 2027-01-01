// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "player/named_boosters.h"

#include "base/ModEvents.h"
#include "object/EntityCondition.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "xrXms/xms_interface.h"

#include <algorithm>
#include <cmath>

namespace
{
using XMS::BoosterRow;

const ModEvents::Event s_begin{"booster_begin"}, s_end{"booster_end"};

static_assert(std::size(ef_boosters_section_names) == eBoostMaxCount);

// Kilograms; all the others are shares, and rates by a game second.
constexpr float most_weight = 1000.f;

float checked_seconds(const float seconds, const float otherwise)
{
    return std::isfinite(seconds) ? std::clamp(seconds, BoosterRow::LeastSeconds, BoosterRow::MostSeconds) : otherwise;
}

CActorCondition* player() { return g_actor && g_actor->g_Alive() ? &g_actor->conditions() : nullptr; }

const vitals::NamedMedicine* working(const CActorCondition& conditions, const pcstr name)
{
    const auto& named = conditions.NamedMedicines();
    const auto it = std::ranges::find_if(named, [name](const auto& one) { return !xr_strcmp(one.name, name); });
    return it == named.end() ? nullptr : &*it;
}

// (name, seconds | nil) -> true | nil, why
int start(lua_State* const L)
{
    const pcstr name = luaL_checkstring(L, 1);
    const float asked = lua_isnoneornil(L, 2) ? 0.f : float(luaL_checknumber(L, 2));
    const BoosterRow* const row = named_boosters::declared(name);
    CActorCondition* const conditions = player();
    if (!row || !conditions)
    {
        lua_pushnil(L);
        lua_pushstring(L, row ? "there is no player" : "no mod.ltx has it in [boosters]");
        return 2;
    }
    const float seconds = lua_isnoneornil(L, 2) ? row->seconds : checked_seconds(asked, row->seconds);
    if (conditions->StartNamed(named_boosters::medicine(*row, seconds)) && s_begin.heard())
        ModEvents::Later([row, seconds] { s_begin.tell(row->name.c_str(), seconds); });
    lua_pushboolean(L, true);
    return 1;
}

// (name) -> whether it worked
int stop(lua_State* const L)
{
    const pcstr name = luaL_checkstring(L, 1);
    CActorCondition* const conditions = player();
    lua_pushboolean(L, conditions && conditions->StopNamed(name));
    return 1;
}

// (name) -> real seconds left, those it was given | nil
int left(lua_State* const L)
{
    const pcstr name = luaL_checkstring(L, 1);
    const CActorCondition* const conditions = player();
    const vitals::NamedMedicine* const works = conditions ? working(*conditions, name) : nullptr;
    if (!works)
        return 0;
    lua_pushnumber(L, works->left);
    lua_pushnumber(L, works->whole);
    return 2;
}

// { name, ... } of those that work
int list(lua_State* const L)
{
    lua_newtable(L);
    const CActorCondition* const conditions = player();
    if (!conditions)
        return 1;
    int count = 0;
    for (const vitals::NamedMedicine& one : conditions->NamedMedicines())
    {
        lua_pushstring(L, one.name.c_str());
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

void bind(lua_State* const L)
{
    lua_register(L, "xms_native_booster_start", &start);
    lua_register(L, "xms_native_booster_stop", &stop);
    lua_register(L, "xms_native_booster_left", &left);
    lua_register(L, "xms_native_booster_list", &list);
}

constexpr pcstr lua = R"lua(
xms.boosters_api = 1
xms.boosters = {
    left = xms_native_booster_left, -- (name) -> real seconds left, those it was given | nil
    list = xms_native_booster_list, -- () -> { name, ... } of those that work
    stop = xms_native_booster_stop, -- (name) -> whether it worked
}
local start, log = xms_native_booster_start, xms_native_log

-- seconds: real ones, 1..86400; nil: those of mod.ltx. One that works already begins its time anew. True, or nil and why not.
function xms.boosters.start(name, seconds)
    local done, why = start(name, seconds)
    if not done then log("! xms.boosters.start: [" .. tostring(name) .. "]: " .. why) end
    return done, why
end
)lua";
} // namespace

const ModApi::Part ModApi::boosters{"boosters", &bind, lua};

namespace named_boosters
{
const XMS::BoosterRow* declared(const std::string_view name)
{
    const auto& rows = XMS::Interface().boosters;
    const auto row = std::ranges::find_if(rows, [name](const BoosterRow& it) { return it.name == name; });
    return row == rows.end() ? nullptr : &*row;
}

vitals::NamedMedicine medicine(const BoosterRow& row, const float seconds)
{
    vitals::NamedMedicine made;
    made.name = row.name.c_str();
    made.left = made.whole = checked_seconds(seconds, row.seconds);
    for (const auto& line : row.gives)
    {
        const xr_string& key = line.first;
        const float value = line.second;
        const auto known = std::ranges::find_if(
            ef_boosters_section_names, [&key](const pcstr name) { return !xr_strcmp(name, key.c_str()); });
        if (known == std::end(ef_boosters_section_names))
        {
            Msg("! XMS: module [%s] mod.ltx [booster.%s] %s: no medicine has such a key", row.module.c_str(), row.name.c_str(),
                key.c_str());
            continue;
        }
        const auto type = EBoostParams(known - std::begin(ef_boosters_section_names));
        const float most = type == eBoostMaxWeight ? most_weight : 1.f;
        const float given = std::isfinite(value) ? std::clamp(value, 0.f, most) : 0.f;
        if (given != value)
            Msg("! XMS: module [%s] mod.ltx [booster.%s] %s = %g is out of 0..%g: %g stands", row.module.c_str(),
                row.name.c_str(), key.c_str(), value, most, given);
        made.gives.emplace_back(type, given);
    }
    return made;
}

void tell_end(const shared_str& name)
{
    if (s_end.heard())
        ModEvents::Later([name] { s_end.tell(name.c_str()); });
}
} // namespace named_boosters

NamedBoosters::NamedBoosters(CActorCondition& conditions, const u16 player, const pcstr section) : m_conditions(conditions)
{
    SaveComponents::attach(SaveComponents::NamedBoosters, player, section, *this);
}

NamedBoosters::~NamedBoosters() { SaveComponents::detach(*this); }

void NamedBoosters::save_state(SaveComponents::Writer& record) const
{
    const auto& named = m_conditions.NamedMedicines();
    if (named.empty())
        return;
    record.write(u16(named.size()));
    for (const vitals::NamedMedicine& one : named)
    {
        const std::span name(one.name.c_str(), one.name.size());
        record.write(one.left);
        record.write(one.whole);
        record.write(u16(name.size()));
        record.write(std::span(reinterpret_cast<const u8*>(name.data()), name.size()));
    }
}

void NamedBoosters::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    struct Kept
    {
        xr_string name;
        float left{}, whole{};
    };
    xr_vector<Kept> kept;
    for (u16 count = record.read<u16>(); count && record.good(); --count)
    {
        Kept& one = kept.emplace_back();
        record.read(one.left, one.whole);
        const std::span<const u8> name = record.bytes(record.read<u16>());
        one.name.assign(name.begin(), name.end());
    }
    if (!record.good())
        return;
    for (const Kept& one : kept)
    {
        const BoosterRow* const row = named_boosters::declared(one.name);
        if (!row)
        {
            Msg("* XMS: the save holds the booster [%s] of a module that is not here: it is over", one.name.c_str());
            continue;
        }
        vitals::NamedMedicine medicine = named_boosters::medicine(*row, one.whole);
        medicine.left = std::isfinite(one.left) ? std::clamp(one.left, 0.f, medicine.whole) : 0.f;
        m_conditions.StartNamed(medicine);
    }
}
