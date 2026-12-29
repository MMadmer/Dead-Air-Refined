// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/Damage.h"

namespace combat
{
namespace
{
// What finishes a wounded character, whoever shoots.
constexpr float finishing_power = 1000.f;

constexpr auto kinds = []
{
    using enum ALife::EHitType;
    std::array<HitKind, eHitTypeMax> table{};
    table[eHitTypeBurn] = {HitKind::Health, eHitTypeBurn, eHitTypeBurn};
    table[eHitTypeLightBurn] = {HitKind::Health, eHitTypeBurn, eHitTypeBurn};
    table[eHitTypeShock] = {HitKind::Health, eHitTypeShock, eHitTypeShock};
    table[eHitTypeStrike] = {HitKind::Health, eHitTypeStrike, eHitTypeStrike};
    table[eHitTypePhysicStrike] = {HitKind::Health, eHitTypePhysicStrike, eHitTypeStrike};
    table[eHitTypeChemicalBurn] = {HitKind::Health, eHitTypeChemicalBurn, eHitTypeChemicalBurn, true};
    table[eHitTypeTelepatic] = {HitKind::Mind, eHitTypeTelepatic, eHitTypeTelepatic, true};
    table[eHitTypeRadiation] = {HitKind::Radiation, eHitTypeRadiation, eHitTypeRadiation, true};
    table[eHitTypeExplosion] = {HitKind::Health, eHitTypeExplosion, eHitTypeExplosion, false, false, true};
    table[eHitTypeFireWound] = {HitKind::Health, eHitTypeFireWound, eHitTypeFireWound, false, true, true};
    table[eHitTypeWound] = {HitKind::Health, eHitTypeWound, eHitTypeWound, false, true, true};
    return table;
}();

// The share of a bullet's power that its piercing has beyond the armour, but never less than the least one.
float beyond(float piercing, float armour, float least_share)
{
    if (piercing <= 0.f)
        return 1.f;
    return std::max((piercing - armour) / piercing, least_share);
}
} // namespace

const HitKind& hit_kind(ALife::EHitType type)
{
    static constexpr HitKind unknown;
    return type < kinds.size() ? kinds[type] : unknown;
}

void through_vest(Load& load, float rank, const Vest* vest)
{
    const float full = load.power;
    load.power = full * rank;
    if (!vest || load.type != ALife::eHitTypeFireWound)
        return;

    if (vest->finishes)
    {
        load.power = finishing_power;
    }
    else if (vest->rule == HitFractionNPC)
    {
        if (fis_zero(vest->armour, EPS))
            return;

        if (load.piercing > vest->armour)
        {
            load.power *= beyond(load.piercing, vest->armour, vest->least_share);
        }
        else
        {
            load.power *= vest->least_share;
            load.wounds = false;
        }
    }
    else if (vest->shares)
    {
        if (load.piercing > EPS && load.piercing > vest->armour)
        {
            // The least share is an amount of power here.
            load.power *= (load.piercing - vest->armour) / load.piercing;
            load.power = std::max(std::max(load.power, vest->least_share), 0.f);
        }
        else
        {
            load.power *= vest->least_share;
            load.wounds = false;
        }
    }
    else
    {
        // The rank does not count.
        load.power = std::max(full - vest->armour, full * vest->least_share);
    }
}

void through_hide(Load& load, float armour, float least_share)
{
    if (load.type != ALife::eHitTypeFireWound)
        return;

    if (!fis_zero(armour, EPS) && load.piercing > armour)
    {
        load.power *= beyond(load.piercing, armour, least_share);
    }
    else
    {
        load.power *= least_share;
        load.wounds = false;
    }
}

bool through_worn(Load& load, const Worn& worn)
{
    const bool bullet = load.type == ALife::eHitTypeFireWound;

    if (worn.rule == HitFraction)
    {
        if (bullet)
        {
            const float held = worn.armour * worn.condition * (1 - load.piercing);
            load.power = std::max(load.power - held, load.power * worn.least_share);
        }
        else
        {
            load.power -= worn.protection * load.worn_share;
        }
        return true;
    }

    const bool placed = load.bone != BI_NONE;
    if (worn.only_named && placed && worn.armour <= 0.f)
        return false;

    if (!bullet)
    {
        load.power = std::max(load.power - worn.protection * load.worn_share, 0.f);
        return true;
    }

    if (!placed || worn.armour < 0.f)
        return false;

    if (load.piercing <= worn.armour * worn.condition)
    {
        load.power *= worn.least_share;
        load.wounds = false;
    }
    return true;
}

Harm harm(const Load& load, const Flesh& flesh)
{
    const HitKind& kind = hit_kind(load.type);

    float power = load.power;
    if (kind.dampened)
        power = std::max(power - flesh.dampening, 0.f);
    power *= flesh.immunity;

    Harm result;
    result.power = power;
    result.wounds = load.wounds && kind.wounds;
    if (kind.harm != HitKind::Radiation)
    {
        result.health = power * flesh.health_share;
        if (kind.by_bone)
            result.health *= flesh.bone_share;
    }
    return result;
}
} // namespace combat
