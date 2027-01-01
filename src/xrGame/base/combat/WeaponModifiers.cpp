// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/WeaponModifiers.h"

#include "xrCore/Text/Scan.h"

namespace combat
{
namespace
{
// configs\engine\weapons.ltx.
struct ModifierRules
{
    float times_most;

    void Read(const Tuning::Section& in) { in(times_most, "times_most"); }
};
const Tuning::Table<ModifierRules> g_modifiers{"engine_weapon_changes"};

// The whole text is one number.
bool whole_number(const std::string_view text, float& number)
{
    char rest[2];
    return scan(text, number, rest) == 1 && std::isfinite(number);
}

bool whole_power(const pcstr list, HitPower& power)
{
    string64 item;
    float number;
    const int count = _GetItemCount(list);
    for (int i = 0; i < count; ++i)
    {
        if (!whole_number(_GetItem(list, i, item), number))
            return false;
    }
    power = read_hit_power(list);
    return count > 0;
}

bool yes_or_no_word(const pcstr text, float& number)
{
    const bool yes = CInifile::isBool(text);
    number = yes ? 1.f : 0.f;
    constexpr pcstr noes[] = {"off", "no", "false", "0"};
    return yes || std::ranges::any_of(noes, [&](const pcstr no) { return !xr_strcmp(text, no); });
}
} // namespace

bool StatModifier::add(const pcstr name, const pcstr text, xr_string& why)
{
    const StatKey* const key = find_stat_key(name);
    if (!key || !key->read)
    {
        why = "a weapon has no such number";
        return false;
    }

    Change change{.key = key};
    std::string_view value = text;
    value.remove_prefix(std::min(value.find_first_not_of(" \t"), value.size()));
    change.factor = value.starts_with('*');
    if (change.factor)
    {
        if (key->change == StatKey::Change::Switch || key->change == StatKey::Change::Extra)
        {
            why = "it is not multiplied";
            return false;
        }
        if (!whole_number(value.substr(1), change.number) || change.number < 0.f || change.number > g_modifiers->times_most)
        {
            string64 said;
            xr_sprintf(said, "a factor is a number from 0 to %g", g_modifiers->times_most);
            why = said;
            return false;
        }
    }
    else if (key->change == StatKey::Change::Switch)
    {
        if (!yes_or_no_word(text, change.number))
        {
            why = "it is true or false";
            return false;
        }
    }
    else if (const bool power = key->unit == StatKey::Unit::Power;
        !(power ? whole_power(text, change.power) : whole_number(value, change.number)))
    {
        why = "it is not a number";
        return false;
    }

    const auto place = std::ranges::lower_bound(m_changes, key, {}, &Change::key);
    if (place != m_changes.end() && place->key == key)
        *place = change;
    else
        m_changes.insert(place, change);
    return true;
}

void StatModifier::apply(WeaponStats& stats) const
{
    for (const Change& change : m_changes)
    {
        const StatKey& key = *change.key;
        const Fvector2 limits = key.limits();
        const auto changed = [&](const float own, const float number) {
            const float value = change.factor ? own * number :
                key.change == StatKey::Change::Given ? number : own + number;
            return std::clamp(value, std::min(limits.x, own), std::max(limits.y, own));
        };

        if (key.unit == StatKey::Unit::Power)
        {
            for (size_t i = 0; i < stats.hit_power.size(); ++i)
                stats.hit_power[i] = changed(stats.hit_power[i], change.factor ? change.number : change.power[i]);
            continue;
        }

        const float own = key.of(stats);
        // What does not shoot gets no rate, and what holds no rounds no magazine.
        if (limits.x > 0.f && own <= 0.f)
            continue;
        key.give(stats, key.change == StatKey::Change::Switch ? change.number : changed(own, change.number));
    }
}

bool WeaponModifiers::put(const shared_str& owner, StatModifier modifier)
{
    if (const auto known = std::ranges::find(m_owners, owner, &Owner::name); known != m_owners.end())
        known->modifier = std::move(modifier);
    else if (m_owners.size() < most_owners)
        m_owners.push_back({owner, std::move(modifier)});
    else
        return false;
    return true;
}

bool WeaponModifiers::drop(const shared_str& owner)
{
    return std::erase_if(m_owners, [&](const Owner& known) { return known.name == owner; }) != 0;
}

void WeaponModifiers::apply(WeaponStats& stats) const
{
    for (const Owner& owner : m_owners)
        owner.modifier.apply(stats);
}
} // namespace combat
