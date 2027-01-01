// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a medicine, a meal or a device may give for a time, and the key each is written under.
#pragma once

#include "xrCore/xrCore.h"

#include <array>

enum EBoostParams
{
    eBoostHpRestore = 0,
    eBoostPowerRestore,
    eBoostRadiationRestore,
    eBoostBleedingRestore,
    eBoostMaxWeight,
    eBoostRadiationProtection,
    eBoostTelepaticProtection,
    eBoostChemicalBurnProtection,
    eBoostBurnImmunity,
    eBoostShockImmunity,
    eBoostRadiationImmunity,
    eBoostTelepaticImmunity,
    eBoostChemicalBurnImmunity,
    eBoostExplImmunity,
    eBoostStrikeImmunity,
    eBoostFireWoundImmunity,
    eBoostWoundImmunity,
    eBoostMaxCount,
};

// The key of a section, and of a booster of a module, that says how much is given of a type.
inline constexpr std::array<pcstr, eBoostMaxCount> ef_boosters_section_names{
    "boost_health_restore",
    "boost_power_restore",
    "boost_radiation_restore",
    "boost_bleeding_restore",
    "boost_max_weight",
    "boost_radiation_protection",
    "boost_telepat_protection",
    "boost_chemburn_protection",
    "boost_burn_immunity",
    "boost_shock_immunity",
    "boost_radiation_immunity",
    "boost_telepat_immunity",
    "boost_chemburn_immunity",
    "boost_explosion_immunity",
    "boost_strike_immunity",
    "boost_fire_wound_immunity",
    "boost_wound_immunity",
};
static_assert(!!ef_boosters_section_names.back());
