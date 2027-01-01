// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/stalker_fire_bursts.h"

#include "base/ai/stalker/ai_stalker_space.h"
#include "xrCore/Tuning.h"

namespace
{
using Burst = FireBursts::Burst;
using Weapon = FireBursts::Weapon;

enum WeaponKind : size_t
{
    Pistol,
    Shotgun,
    Sniper,
    Automatic,
    Other,
};
constexpr std::array<pcstr, FireBursts::kinds> weapon_keys{"pstl", "shtg", "snp", "mchg", "auto"};

// Every number of a kind of weapon with the three parts of its key.
void each_number(Weapon& weapon, const auto& number)
{
    constexpr std::pair<pcstr, Burst Weapon::*> distances[]{
        {"far", &Weapon::far_off}, {"medium", &Weapon::medium}, {"close", &Weapon::close}};
    constexpr std::pair<pcstr, u32 Burst::*> numbers[]{{"min_queue_size", &Burst::least_rounds},
        {"max_queue_size", &Burst::most_rounds}, {"min_queue_interval", &Burst::least_pause},
        {"max_queue_interval", &Burst::most_pause}};
    for (const auto& [distance, burst] : distances)
        for (const auto& [name, value] : numbers)
            number(name, distance, (weapon.*burst).*value);
}

void each_distance(Weapon& weapon, const auto& number)
{
    number("med", weapon.medium_from);
    number("far", weapon.far_from);
}

struct BurstKey
{
    string64 text;

    BurstKey(pcstr weapon, pcstr number, pcstr distance) { xr_sprintf(text, "%s_%s_%s", weapon, number, distance); }
    operator pcstr() const { return text; }
};

struct UsualBursts
{
    FireBursts::Weapons weapons;

    void Read(const Tuning::Section& in)
    {
        for (size_t i = 0; i < weapons.size(); ++i)
        {
            each_number(weapons[i], [&](const pcstr name, const pcstr distance, u32& value) {
                in(value, BurstKey(weapon_keys[i], name, distance));
            });
            each_distance(weapons[i], [&](const pcstr distance, float& value) {
                in(value, BurstKey(weapon_keys[i], "queue_fire_dist", distance));
            });
        }
    }
};
const Tuning::Table<UsualBursts> g_usual_bursts{"engine_stalker_bursts"};
} // namespace

void FireBursts::load(const pcstr section)
{
    m_weapons = g_usual_bursts->weapons;
    for (size_t i = 0; i < m_weapons.size(); ++i)
    {
        each_number(m_weapons[i], [&](const pcstr name, const pcstr distance, u32& value) {
            // Older sections name the rest of the weapons by the word itself.
            if (i == Other)
                value = pSettings->read_if_exists<u32>(section, BurstKey("weapon", name, distance), value);
            const u32 own = pSettings->read_if_exists<u32>(section, BurstKey(weapon_keys[i], name, distance), u32(-1));
            if (own != u32(-1))
                value = own;
        });
        each_distance(m_weapons[i], [&](const pcstr distance, float& value) {
            value = pSettings->read_if_exists<float>(section, BurstKey(weapon_keys[i], "queue_fire_dist", distance), value);
        });
    }
}

const FireBursts::Burst& FireBursts::at(const StalkerSpace::WeaponTypes weapon, const float distance) const
{
    using StalkerSpace::WeaponTypes;
    size_t kind = Other;
    switch (weapon)
    {
    case WeaponTypes::Pistol: kind = Pistol; break;
    case WeaponTypes::Shotgun: kind = Shotgun; break;
    case WeaponTypes::SniperRifle: kind = Sniper; break;
    case WeaponTypes::SubmashineGun:
    case WeaponTypes::MashineGun: kind = Automatic; break;
    default: break;
    }
    return m_weapons[kind].at(distance);
}
