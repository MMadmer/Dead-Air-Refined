// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a stalker fires: bursts of so many rounds with such pauses between them, by the kind of his weapon and the distance.
#pragma once

#include <array>

namespace StalkerSpace { enum class WeaponTypes : u32; }

class FireBursts
{
public:
    struct Burst
    {
        u32 least_rounds, most_rounds;
        u32 least_pause, most_pause; // ms
    };
    // Of one kind of weapon.
    struct Weapon
    {
        Burst far_off, medium, close;
        float medium_from, far_from; // metres

        const Burst& at(float distance) const
        {
            return distance > far_from ? far_off : distance > medium_from ? medium : close;
        }
    };
    static constexpr size_t kinds = 5;
    using Weapons = std::array<Weapon, kinds>;

    // What a section says, and where it is silent configs\engine\stalker_bursts.ltx.
    void load(pcstr section);
    const Burst& at(StalkerSpace::WeaponTypes weapon, float distance) const;

private:
    Weapons m_weapons{};
};
