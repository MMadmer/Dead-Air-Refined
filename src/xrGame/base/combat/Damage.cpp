// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/combat/Damage.h"

#include "base/alife_space.h"
#include "xrCore/Tuning.h"

namespace combat
{
namespace
{
// configs\engine\weapons.ltx.
struct FinishingShot
{
    float power;

    void Read(const Tuning::Section& in) { in(power, "power"); }
};
const Tuning::Table<FinishingShot> g_finishing_shot{"engine_finishing_shot"};

// configs\engine\hit_kinds.ltx.
struct HitKinds
{
    std::array<HitKind, ALife::eHitTypeMax> of;

    static HitKind::Harm harm_named(const xr_string& word)
    {
        if (word == "health")
            return HitKind::Health;
        if (word == "mind")
            return HitKind::Mind;
        return word == "radiation" ? HitKind::Radiation : HitKind::Unknown;
    }

    void Read(const Tuning::Section& in)
    {
        in.each([&](const pcstr type, pcstr) {
            xr_vector<xr_string> words;
            in(words, type);
            R_ASSERT3(words.size() >= 3 && harm_named(words[0]) != HitKind::Unknown,
                "A type of hit says what it harms, its immunity and its boosters", type);

            const auto says = [&](const pcstr word) {
                return std::ranges::any_of(words, [&](const xr_string& said) { return said == word; });
            };
            of[ALife::g_tfString2HitType(type)] = {harm_named(words[0]), ALife::g_tfString2HitType(words[1].c_str()),
                ALife::g_tfString2HitType(words[2].c_str()), says("dampened"), says("by_bone"), says("wounds")};
        });
    }
};
const Tuning::Table<HitKinds> g_kinds{"engine_hit_kinds"};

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
    return type < g_kinds->of.size() ? g_kinds->of[type] : unknown;
}

void through_vest(Load& load, float rank, const Vest* vest)
{
    const float full = load.power;
    load.power = full * rank;
    if (!vest || load.type != ALife::eHitTypeFireWound)
        return;

    if (vest->finishes)
    {
        load.power = g_finishing_shot->power;
    }
    else if (vest->rule == HitFractionNPC)
    {
        if (fis_zero(vest->armour, EPS))
            return;

        load.power *= load.piercing > vest->armour ? beyond(load.piercing, vest->armour, vest->least_share) :
                                                     vest->least_share;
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

    load.power *= !fis_zero(armour, EPS) && load.piercing > armour ? beyond(load.piercing, armour, least_share) :
                                                                     least_share;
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
