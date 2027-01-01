// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What scripts change of a weapon while they need it, over its section and its upgrades. Each owner has one set of
// changes, and they take effect in the order the owners came. A change never leads past the limits of its number
// (WeaponStats.cpp); a weapon whose section is past them already stays where it is.
#pragma once

#include "base/combat/WeaponStats.h"

namespace combat
{
class StatModifier
{
public:
    // A number by the name it has in a section: "12" does what it would in an upgrade, "*0.8" leaves that part of what
    // the weapon has. False, and nothing is added: `why` says what is wrong.
    bool add(pcstr name, pcstr text, xr_string& why);

    bool empty() const { return m_changes.empty(); }
    void apply(WeaponStats& stats) const;

private:
    struct Change
    {
        const StatKey* key{};
        bool factor{};
        float number{};
        HitPower power{};
    };

    xr_vector<Change> m_changes; // in the order of the keys, however they were given
};

class WeaponModifiers
{
public:
    static constexpr size_t most_owners = 32;

    // In the place of what the owner asked for before. False: the weapon has as many owners as it may.
    bool put(const shared_str& owner, StatModifier modifier);
    bool drop(const shared_str& owner); // false: there was none
    void clear() { m_owners.clear(); }

    bool empty() const { return m_owners.empty(); }
    void apply(WeaponStats& stats) const;

private:
    struct Owner
    {
        shared_str name;
        StatModifier modifier;
    };

    xr_vector<Owner> m_owners;
};
} // namespace combat
