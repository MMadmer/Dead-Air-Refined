// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What time does to a body (xrGame/object/condition/Vitals.h) against the update of release 1.6.8, line by line as its condition had
// it: a night of sleep and a day of hits give the same numbers to the last bit. Then what a forecast, a medicine and a
// closed wound promise.
#include "xrCore/xrCore.h"

#include "xrGame/object/condition/Vitals.h"

#include "check.h"

#include <cmath>
#include <limits>
#include <random>
#include <vector>

namespace
{
using namespace ALife;

// The numbers of the player of the shipped configuration, near enough.
constexpr vitals::Nature nature{.least_wound = 0.0001f, .outlives_from = 0.4f, .last_chance = 0.05f, .spared_for = 1.f};
constexpr vitals::Hunger hunger{.satiety = 0.00001f, .health = 0.00005f, .critical = 0.25f};
constexpr vitals::Rates rates{.health = 0.00001f,
    .bleeding = 0.0006f,
    .radiation_harm = 0.00025f,
    .wounds = 0.0002f,
    .radiation = 0.00002f,
    .psy_health = 0.0002f,
    .morale = 0.01f};

vitals::State player()
{
    vitals::State body;
    body.rates = rates;
    return body;
}

vitals::Needs wants()
{
    vitals::Needs needs;
    needs.satiety_power = 0.0005f;
    return needs;
}

void wound(vitals::State& body, const u16 bone, const float size)
{
    body.wounds.emplace_back(bone).AddHit(size, eHitTypeWound);
}

void give(vitals::Needs& needs, const EBoostParams type, const float value, const float time)
{
    SBooster medicine;
    medicine.m_type = type;
    medicine.fBoostValue = value;
    medicine.fBoostTime = time;
    needs.medicines[type] = medicine;
}

// The step of the release at the usual pace of the day, without what is worn.
struct Released
{
    float health{1.f}, power{1.f}, radiation{}, psy{1.f}, morale{1.f}, satiety{1.f};
    float d_health{}, d_power{}, d_radiation{}, d_psy{}, d_morale{};
    float invulnerable_until{};
    vitals::Rates v{rates};
    float satiety_power{0.0005f};
    std::vector<CWound> wounds;

    void step(const float dt, const float now)
    {
        if (satiety > 0)
        {
            satiety -= hunger.satiety * dt;
            clamp(satiety, 0.0f, 1.0f);
        }
        const float effective = std::min(satiety * 2.0f, 1.0f);
        const float koef = (effective - hunger.critical) /
            (effective >= hunger.critical ? 1.0f - hunger.critical : hunger.critical);
        d_health += hunger.health * koef * dt;
        d_power += satiety_power * effective * dt;

        if (health <= 0)
            return;
        float speed = 0.f;
        for (const CWound& w : wounds)
            speed += w.TotalSize();
        speed = wounds.empty() ? 0.f : speed / wounds.size();
        d_health -= speed * dt * v.bleeding;
        d_health += dt * v.health;
        for (CWound& w : wounds)
        {
            w.Incarnation(v.wounds * dt, nature.least_wound);
            if (0 == w.TotalSize())
                w.SetDestroy(true);
        }
        if (radiation > 0)
        {
            d_radiation -= v.radiation * dt;
            d_health -= v.radiation_harm * radiation * dt;
        }
        d_psy += v.psy_health * dt;
        if (morale < 1.f)
            d_morale += v.morale * dt;

        if (now > invulnerable_until)
        {
            if (health > nature.outlives_from && health + d_health < 0)
            {
                health = nature.last_chance;
                invulnerable_until = now + nature.spared_for;
            }
            else
                health += d_health;
        }
        power += d_power;
        psy += d_psy;
        morale += d_morale;
        radiation += d_radiation;
        d_health = d_power = d_radiation = d_psy = d_morale = 0.f;
        clamp(health, -0.01f, 1.f);
        clamp(power, 0.f, 1.f);
        clamp(radiation, 0.f, 1.f);
        clamp(morale, 0.f, 1.f);
        clamp(psy, 0.f, 1.f);
    }
};

void same(const vitals::State& body, const vitals::Needs& needs, const Released& old, const char* what, const int step)
{
    CHECK(body.health == old.health, "%s, step %d: health %.9g, released %.9g", what, step, body.health, old.health);
    CHECK(body.power == old.power, "%s, step %d: power %.9g, released %.9g", what, step, body.power, old.power);
    CHECK(body.radiation == old.radiation, "%s, step %d: radiation", what, step);
    CHECK(body.psy_health == old.psy, "%s, step %d: psy health", what, step);
    CHECK(body.morale == old.morale, "%s, step %d: morale", what, step);
    CHECK(needs.satiety == old.satiety, "%s, step %d: satiety", what, step);
}
} // namespace

TEST(vitals, a_night_of_sleep_is_the_released_one)
{
    const vitals::Around around{.now = 100.f, .time_factor = 10.f};
    for (const float dose : {0.f, 0.1f, 0.6f})
    {
        vitals::State body = player();
        vitals::Needs needs = wants();
        Released old;
        body.radiation = old.radiation = dose;
        body.health = old.health = 0.7f;
        body.power = old.power = 0.2f;
        needs.satiety = old.satiety = 0.3f;
        wound(body, 5, 0.4f);
        wound(body, 9, 0.02f);
        old.wounds.assign(body.wounds.begin(), body.wounds.end());

        constexpr int steps = 8 * 3600 / 5;
        for (int step = 0; step < steps; ++step)
        {
            vitals::pass(body, needs, nature, hunger, around, 5.f);
            old.step(5.f, 100.f);
        }
        same(body, needs, old, "sleep", steps);
        CHECK(body.wounds[1].GetDestroy(), "a small wound closes over a night");
    }
}

// Frames of uneven length, hits between them; many of them would kill.
TEST(vitals, a_day_of_hits_is_the_released_one)
{
    std::mt19937 random(7);
    std::uniform_real_distribution<float> share(0.f, 1.f);
    int deaths = 0, spared = 0;
    for (int life = 0; life < 40; ++life)
    {
        vitals::State body = player();
        vitals::Needs needs = wants();
        Released old;
        float now = 10.f;
        int step = 0;
        for (; step < 4000 && old.health > 0.f; ++step)
        {
            const float dt = 0.02f + 0.3f * share(random);
            now += dt / 10.f;
            if (share(random) < 0.01f)
            {
                const float blow = share(random) * 1.2f;
                body.change_health(-blow, true);
                old.d_health -= blow;
                body.pending.power -= blow * 0.5f;
                old.d_power -= blow * 0.5f;
                body.pending.radiation += blow * 0.1f;
                old.d_radiation += blow * 0.1f;
                wound(body, u16(step), blow);
                old.wounds.push_back(body.wounds.back());
            }
            const bool was_spared = old.invulnerable_until > now;
            vitals::pass(body, needs, nature, hunger, {.now = now, .time_factor = 10.f}, dt);
            old.step(dt, now);
            spared += !was_spared && old.invulnerable_until > now;
        }
        same(body, needs, old, "hits", step);
        deaths += old.health <= 0.f;
    }
    CHECK(deaths > 0 && spared > 0, "%d deaths, spared %d times: the edge was not met", deaths, spared);
}

TEST(vitals, a_forecast_tells_what_the_night_does_and_leaves_no_trace)
{
    const vitals::Worn belt[]{{.health = 0.000005f, .radiation = 0.00001f}, {.radiation = -0.000004f}};
    const vitals::Around around{.now = 5.f, .time_factor = 10.f, .worn = belt};
    for (const float dose : {0.05f, 0.9f})
    {
        vitals::State body = player();
        vitals::Needs needs = wants();
        body.radiation = dose;
        body.health = 0.6f;
        wound(body, 3, 0.3f);
        give(needs, eBoostRadiationRestore, 0.0002f, 60.f);
        give(needs, eBoostMaxWeight, 20.f, 60.f);

        const vitals::Forecast told = vitals::forecast(body, needs, nature, hunger, around, {}, 8 * 3600.f);
        CHECK(body.radiation == dose && needs.medicines.size() == 2 && body.wounds[0].BloodSize() == 0.3f);

        CHECK(vitals::boosted(needs, eBoostMaxWeight, 30.f) == 50.f);
        vitals::pass_long(body, needs, nature, hunger, around, 8 * 3600.f);
        const float weight = vitals::boosted(needs, eBoostMaxWeight, 30.f);
        CHECK(weight == (told.death_at < 0.f || told.death_at >= 600.f ? 30.f : 50.f), "weight %g", weight);
        CHECK((body.health <= 0.f) == (told.least_health <= 0.f), "dose %g: told %g, came to %g", dose, told.least_health,
            body.health);
        CHECK(told.least_health <= body.health);
    }
}

TEST(vitals, the_cause_is_what_took_the_most)
{
    const vitals::Around around{.now = 5.f, .time_factor = 10.f};
    vitals::State body = player();
    vitals::Needs needs = wants();
    CHECK(vitals::forecast(body, needs, nature, hunger, around, {}, 3600.f).cause == vitals::Threat::None);

    body.radiation = 1.f;
    const vitals::Forecast dose = vitals::forecast(body, needs, nature, hunger, around, {}, 8 * 3600.f);
    CHECK(dose.cause == vitals::Threat::Radiation && dose.death_at > 0.f);

    body.radiation = 0.f;
    const vitals::Forecast field = vitals::forecast(body, needs, nature, hunger, around, {.health = 0.001f}, 3600.f);
    CHECK(field.cause == vitals::Threat::Surroundings && field.death_at > 0.f);

    needs.satiety = 0.f;
    CHECK(vitals::forecast(body, needs, nature, hunger, around, {}, 3600.f).cause == vitals::Threat::Hunger);
}

// A medicine is told by real seconds, and by the pace of the day it acts as much as at the usual one.
TEST(vitals, a_medicine_gives_the_same_at_any_pace)
{
    const auto left = [](const float time_factor)
    {
        const vitals::Around around{.now = 5.f, .time_factor = time_factor, .item_pace = 10.f / time_factor};
        vitals::State body;
        vitals::Needs needs;
        body.radiation = 0.9f;
        give(needs, eBoostRadiationRestore, 0.001f, 30.f);
        for (int frame = 0; frame < 4000; ++frame)
            vitals::pass(body, needs, nature, hunger, around, time_factor / 100.f);
        CHECK(needs.medicines.empty() && vitals::boosted(needs, body.rates).radiation == 0.f);
        return body.radiation;
    };
    CHECK_NEAR(left(10.f), 0.6f, 1e-3f);
    CHECK_NEAR(left(5.f), left(10.f), 1e-3f);
    CHECK_NEAR(left(20.f), left(10.f), 1e-3f);
}

// Medicines, boosters of modules and scripts: whoever asks for a type hears of all three.
TEST(vitals, what_is_given_of_a_type_is_one_number_for_everybody)
{
    vitals::Needs needs;
    give(needs, eBoostRadiationProtection, 0.25f, 30.f);
    needs.named.push_back({"calm", 2.f, 2.f, {{eBoostRadiationProtection, 0.5f}, {eBoostHpRestore, 0.5f}}});
    needs.by_scripts[eBoostRadiationProtection] = 0.125f;
    needs.by_scripts[eBoostHpRestore] = 0.25f;
    CHECK(vitals::boosted(needs, eBoostRadiationProtection) == 0.875f);
    const combat::Boosters shield = vitals::boosted_against(needs, eHitTypeRadiation);
    CHECK(shield.dampening == 0.875f && shield.immunity == 0.f);
    CHECK(vitals::boosted(needs, vitals::Rates{.health = 1.f}).health == 1.75f);

    // The time of the booster of a module is over; what a script gave stays until it takes it back.
    vitals::wear_off(needs, {.time_factor = 10.f}, 30.f);
    CHECK(vitals::boosted(needs, eBoostRadiationProtection) == 0.375f);
    CHECK(vitals::boosted(needs, vitals::Rates{.health = 1.f}).health == 1.25f);
}

TEST(vitals, what_acts_over_time_gives_all_of_it)
{
    const vitals::Around around{.now = 5.f, .time_factor = 10.f};
    vitals::State body;
    vitals::Needs needs;
    body.health = 0.2f;
    SMedicineInfluenceValues salve;
    salve.fHealth = 0.3f;
    salve.fTimeTotal = 20.f;
    vitals::take_slowly(needs, salve);

    for (int frame = 0; frame < 1000; ++frame)
        vitals::pass(body, needs, nature, {.critical = 0.5f}, around, 0.1f);
    CHECK_NEAR(body.health, 0.35f, 2e-3f);
    // The second one takes the rest of the first along.
    vitals::take_slowly(needs, salve);
    for (int frame = 0; frame < 2100; ++frame)
        vitals::pass(body, needs, nature, {.critical = 0.5f}, around, 0.1f);
    CHECK_NEAR(body.health, 0.8f, 4e-3f);
    CHECK(!needs.taken.InProcess());
}

TEST(vitals, what_a_save_holds_of_a_medicine_that_is_over_is_nothing)
{
    const vitals::Around around{.now = 5.f, .time_factor = 10.f};
    constexpr float junk = std::numeric_limits<float>::quiet_NaN();
    vitals::State body;
    vitals::Needs needs;
    body.health = 0.2f;
    needs.taken.fHealth = needs.taken.fPower = needs.taken.fSatiety = needs.taken.fRadiation = junk;
    needs.taken.fWoundsHeal = needs.taken.fMaxPowerUp = needs.taken.fAlcohol = std::numeric_limits<float>::infinity();
    needs.taken.fTimeTotal = needs.taken.fTimeCurrent = -1.f;

    SMedicineInfluenceValues salve;
    salve.fHealth = 0.3f;
    salve.fTimeTotal = 20.f;
    vitals::take_slowly(needs, salve);
    CHECK(needs.taken.fHealth == 0.3f && needs.taken.fPower == 0.f && needs.taken.fAlcohol == 0.f);
    for (int frame = 0; frame < 2100; ++frame)
        vitals::pass(body, needs, nature, {.critical = 0.5f}, around, 0.1f);
    CHECK_NEAR(body.health, 0.5f, 4e-3f);
    CHECK(std::isfinite(body.power) && std::isfinite(body.radiation) && std::isfinite(needs.satiety) &&
        std::isfinite(needs.alcohol));
}

TEST(vitals, a_hit_opens_a_closed_wound_again)
{
    vitals::State body;
    wound(body, 2, 0.1f);
    body.close_wounds(1.f, 0.001f);
    CHECK(body.wounds[0].GetDestroy() && body.bleeding() == 0.f);
    body.wounds[0].AddHit(0.2f, eHitTypeWound);
    CHECK(!body.wounds[0].GetDestroy());
    CHECK_NEAR(body.bleeding(), 0.2f, 1e-6f);
}

TEST(vitals, the_dead_and_the_unharmed_are_left_alone)
{
    vitals::State body = player();
    body.health = 0.f;
    body.change_health(1.f, true);
    vitals::pass(body, body.rates, nature, {.now = 5.f}, 5.f);
    CHECK(body.health == 0.f);

    body = player();
    wound(body, 2, 1.f);
    body.radiation = 1.f;
    body.change_health(-1.f, false);
    for (int step = 0; step < 100; ++step)
        vitals::pass(body, body.rates, nature, {.now = 5.f, .harmed = false}, 5.f);
    CHECK(body.health == 1.f);
}
