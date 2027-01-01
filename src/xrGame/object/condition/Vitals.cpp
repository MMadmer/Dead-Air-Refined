// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "object/condition/Vitals.h"

#include "base/Wound.h"

namespace vitals
{
namespace
{
// What has a time of its own gives as much at any pace of the day; what scripts give goes by the day.
float timed(const Needs& needs, const EBoostParams type, const float own = 0.f)
{
    const auto found = needs.medicines.find(type);
    float sum = found == needs.medicines.end() ? own : own + found->second.fBoostValue;
    for (const NamedMedicine& medicine : needs.named)
    {
        for (const auto& [what, value] : medicine.gives)
            sum += what == type ? value : 0.f;
    }
    return sum;
}

float real_seconds(const Around& around, const float dt)
{
    return fis_zero(around.time_factor) ? 0.f : dt / around.time_factor;
}

float fed(const Needs& needs) { return std::min(needs.satiety * g_living_body->fed, 1.f); }

// The medicines taken over a while.
void take_on(State& body, Needs& needs, const Nature& nature, const Around& around, const float dt)
{
    SMedicineInfluenceValues& taken = needs.taken;
    if (!taken.InProcess())
        return;
    const float now = std::min(real_seconds(around, dt), taken.fTimeCurrent);
    take(body, needs, taken, now / taken.fTimeTotal, nature.least_wound, around.harmed);
    taken.fTimeCurrent -= now;
}
} // namespace

float State::bleeding() const
{
    if (wounds.empty())
        return 0.f;
    float sum = 0.f;
    for (const CWound& wound : wounds)
        sum += wound.TotalSize();
    return sum / wounds.size();
}

void State::close_wounds(const float by, const float least)
{
    for (CWound& wound : wounds)
    {
        wound.Incarnation(by, least);
        if (wound.TotalSize() == 0.f)
            wound.SetDestroy(true);
    }
}

float boosted(const Needs& needs, const EBoostParams type, const float own)
{
    return timed(needs, type, own) + needs.by_scripts[type];
}

Rates boosted(const Needs& needs, Rates own)
{
    own.health = boosted(needs, eBoostHpRestore, own.health);
    own.wounds = boosted(needs, eBoostBleedingRestore, own.wounds);
    own.radiation = boosted(needs, eBoostRadiationRestore, own.radiation);
    return own;
}

combat::Boosters boosted_against(const Needs& needs, const ALife::EHitType hit)
{
    const auto of = [&needs](const EBoostParams type) { return boosted(needs, type); };
    switch (hit)
    {
    case ALife::eHitTypeRadiation: return {of(eBoostRadiationImmunity), of(eBoostRadiationProtection)};
    case ALife::eHitTypeTelepatic: return {of(eBoostTelepaticImmunity), of(eBoostTelepaticProtection)};
    case ALife::eHitTypeChemicalBurn: return {of(eBoostChemicalBurnImmunity), of(eBoostChemicalBurnProtection)};
    case ALife::eHitTypeBurn: return {.immunity = of(eBoostBurnImmunity)};
    case ALife::eHitTypeShock: return {.immunity = of(eBoostShockImmunity)};
    case ALife::eHitTypeExplosion: return {.immunity = of(eBoostExplImmunity)};
    case ALife::eHitTypeStrike: return {.immunity = of(eBoostStrikeImmunity)};
    case ALife::eHitTypeFireWound: return {.immunity = of(eBoostFireWoundImmunity)};
    case ALife::eHitTypeWound: return {.immunity = of(eBoostWoundImmunity)};
    default: return {};
    }
}

void take(State& body, const SMedicineInfluenceValues& what, const float share, const float least_wound, const bool harmed)
{
    body.change_health(what.fHealth * share, harmed);
    body.pending.power += what.fPower * share;
    body.pending.radiation += what.fRadiation * share;
    body.close_wounds(what.fWoundsHeal * share, least_wound);
    body.power_max = std::clamp(body.power_max + what.fMaxPowerUp * share, g_living_body->power_max_least, 1.f);
}

void take(State& body, Needs& needs, const SMedicineInfluenceValues& what, const float share, const float least_wound,
    const bool harmed)
{
    take(body, what, share, least_wound, harmed);
    needs.satiety = std::clamp(needs.satiety + what.fSatiety * share, 0.f, 1.f);
    needs.alcohol += what.fAlcohol * share;
}

void take_slowly(Needs& needs, const SMedicineInfluenceValues& what)
{
    SMedicineInfluenceValues& taken = needs.taken;
    // Of a medicine that is over a save may hold anything, and no number times nothing makes a NaN of it a zero.
    if (!taken.InProcess())
        taken = {};
    const float left = taken.InProcess() ? taken.fTimeCurrent / taken.fTimeTotal : 0.f;
    const auto add = [&](float SMedicineInfluenceValues::* const part) { taken.*part = taken.*part * left + what.*part; };
    add(&SMedicineInfluenceValues::fHealth);
    add(&SMedicineInfluenceValues::fPower);
    add(&SMedicineInfluenceValues::fSatiety);
    add(&SMedicineInfluenceValues::fRadiation);
    add(&SMedicineInfluenceValues::fWoundsHeal);
    add(&SMedicineInfluenceValues::fMaxPowerUp);
    add(&SMedicineInfluenceValues::fAlcohol);
    taken.fTimeTotal = std::max(what.fTimeTotal, taken.fTimeCurrent);
    taken.fTimeCurrent = taken.fTimeTotal;
}

void wear(State& body, Needs& needs, const Nature& nature, const Around& around, const float dt)
{
    const float time = dt * g_living_body->worn_pace * around.item_pace;
    for (const Worn& worn : around.worn)
    {
        body.close_wounds(worn.bleeding * time, nature.least_wound);
        body.change_health(worn.health * time, around.harmed);
        body.pending.power += worn.power * time;
        needs.satiety = std::clamp(needs.satiety + worn.satiety * time, 0.f, 1.f);
        body.pending.radiation += worn.radiation * time;
    }
}

void digest(State& body, Needs& needs, const Hunger& hunger, const Around& around, const float dt)
{
    const float power = boosted(needs, eBoostPowerRestore, needs.satiety_power) +
        timed(needs, eBoostPowerRestore) * (around.item_pace - 1.f);

    if (needs.satiety > 0.f)
        needs.satiety = std::clamp(needs.satiety - hunger.satiety * dt, 0.f, 1.f);
    if (!around.starves)
        return;

    const float now = fed(needs);
    const float share = (now - hunger.critical) / (now >= hunger.critical ? 1.f - hunger.critical : hunger.critical);
    body.pending.health += hunger.health * share * dt;
    body.pending.power += power * now * dt;
}

void wear_off(Needs& needs, const Around& around, const float dt)
{
    const float passed = real_seconds(around, dt);
    for (auto it = needs.medicines.begin(); it != needs.medicines.end();)
    {
        float& left = it->second.fBoostTime;
        left -= passed;
        it = left > 0.f ? std::next(it) : needs.medicines.erase(it);
    }
    for (auto it = needs.named.begin(); it != needs.named.end();)
    {
        it->left -= passed;
        if (it->left > 0.f)
        {
            ++it;
            continue;
        }
        needs.ended.push_back(it->name);
        it = needs.named.erase(it);
    }
}

// The order decides near death: what bleeds and heals, then the dose; what is due is taken in last, all of it at once.
void pass(State& body, const Rates& rates, const Nature& nature, const Around& around, const float dt)
{
    if (body.health <= 0.f)
        return;
    Pending& due = body.pending;

    if (around.harmed)
        due.health -= body.bleeding() * dt * rates.bleeding;
    due.health += dt * rates.health;
    body.close_wounds(rates.wounds * dt, nature.least_wound);

    if (body.radiation > 0.f)
    {
        due.radiation -= rates.radiation * dt;
        if (around.harmed)
            due.health -= rates.radiation_harm * body.radiation * dt;
    }
    due.psy_health += rates.psy_health * dt;
    if (body.morale < 1.f)
        due.morale += rates.morale * dt;

    if (around.now > body.spared_until)
    {
        if (body.health > nature.outlives_from && body.health + due.health < 0.f)
        {
            body.health = nature.last_chance;
            body.spared_until = around.now + nature.spared_for;
        }
        else
            body.health += due.health;
    }

    body.health = std::clamp(body.health, g_living_body->health_least, body.health_max);
    body.power = std::clamp(body.power + due.power, 0.f, body.power_max);
    body.radiation = std::clamp(body.radiation + due.radiation, 0.f, 1.f);
    body.psy_health = std::clamp(body.psy_health + due.psy_health, 0.f, 1.f);
    body.morale = std::clamp(body.morale + due.morale, 0.f, 1.f);
    due = {};
}

void pass(State& body, Needs& needs, const Nature& nature, const Hunger& hunger, const Around& around, const float dt)
{
    wear(body, needs, nature, around, dt);
    take_on(body, needs, nature, around, dt);
    digest(body, needs, hunger, around, dt);
    wear_off(needs, around, dt);

    Rates rates = boosted(needs, body.rates);
    const float pace = around.item_pace - 1.f;
    rates.health += timed(needs, eBoostHpRestore) * pace;
    rates.wounds += timed(needs, eBoostBleedingRestore) * pace;
    rates.radiation += timed(needs, eBoostRadiationRestore) * pace;
    pass(body, rates, nature, around, dt);
}

void pass_long(
    State& body, Needs& needs, const Nature& nature, const Hunger& hunger, const Around& around, const float seconds)
{
    for (float left = seconds; left > 0.f && body.health > 0.f;)
    {
        const float dt = std::min(left, g_living_body->long_step);
        left -= dt;
        pass(body, needs, nature, hunger, around, dt);
    }
}

Forecast forecast(State body, Needs needs, const Nature& nature, const Hunger& hunger, const Around& around,
    const Exposure& exposure, const float seconds)
{
    Forecast result{.least_health = body.health};
    std::array<float, size_t(Threat::Surroundings) + 1> lost{};
    for (float at = 0.f; at < seconds;)
    {
        const float dt = std::min(seconds - at, g_living_body->long_step);
        body.pending.radiation += exposure.radiation * dt;
        body.pending.psy_health -= exposure.psy_health * dt;
        body.change_health(-exposure.health * dt, around.harmed);

        // Who took what, for the message alone.
        lost[size_t(Threat::Radiation)] += body.rates.radiation_harm * body.radiation * dt;
        lost[size_t(Threat::Bleeding)] += body.bleeding() * body.rates.bleeding * dt;
        if (const float now = fed(needs); now < hunger.critical)
            lost[size_t(Threat::Hunger)] += hunger.health * (hunger.critical - now) / hunger.critical * dt;
        lost[size_t(Threat::Surroundings)] += exposure.health * dt;

        pass(body, needs, nature, hunger, around, dt);
        at += dt;
        result.least_health = std::min(result.least_health, body.health);
        if (body.health <= 0.f)
        {
            result.death_at = at;
            break;
        }
    }
    for (size_t threat = 1; threat < lost.size(); ++threat)
        if (lost[threat] > lost[size_t(result.cause)])
            result.cause = Threat(threat);
    return result;
}
} // namespace vitals
