// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What time does to a living body: a value stepped forward by plain numbers, which touches nothing else. The objects of the
// game gather what is around the body, call these and answer for what comes of it; a forecast steps a copy.
#pragma once

#include "xrCommon/xr_map.h"
#include "base/Wound.h"
#include "base/boosters.h"
#include "base/combat/Damage.h"
#include "xrCore/Tuning.h"

#include <array>
#include <span>

// configs\engine\living.ltx
struct LivingBody
{
    float health_least, health_floor, power_max_least;
    float fed, worn_pace, long_step, limps_below;
    float morale, accuracy, intelligence, food;

    void Read(const Tuning::Section& in)
    {
        in(health_least, "health_least", -flt_max, 0.f);
        in(health_floor, "health_floor", -flt_max, 0.f);
        in(power_max_least, "power_max_least", 0.f, 1.f);
        in(fed, "fed");
        in(worn_pace, "worn_pace");
        in(long_step, "long_step", EPS_L);
        in(limps_below, "limps_below");
        in(morale, "morale");
        in(accuracy, "accuracy");
        in(intelligence, "intelligence");
        in(food, "food");
    }
};
inline const Tuning::Table<LivingBody> g_living_body{"engine_living"};

// Real seconds left, and what is given meanwhile.
struct SBooster
{
    float fBoostTime{-1.f};
    float fBoostWhole{}; // what fBoostTime was when it was taken; a save keeps only what is left
    float fBoostValue{};
    EBoostParams m_type{eBoostHpRestore};

    void Load(const shared_str& sect, EBoostParams type);
};

// What a thing eaten or drunk gives: at once, or spread evenly over fTimeTotal real seconds.
struct SMedicineInfluenceValues
{
    float fHealth{};
    float fPower{};
    float fSatiety{};
    float fRadiation{};
    float fWoundsHeal{};
    float fMaxPowerUp{};
    float fAlcohol{};
    float fTimeTotal{-1.f};
    float fTimeCurrent{-1.f};

    bool InProcess() const { return fTimeCurrent > 0.0f; }
    void Load(const shared_str& sect);
};

namespace vitals
{
// All of them by a game second. A body keeps its own; what boosters add is counted from Needs when it is asked for.
struct Rates
{
    // Health: restored by itself, lost to an open wound of size 1 and to a full dose of radiation.
    float health{};
    float bleeding{};
    float radiation_harm{};
    // What a wound closes by and what leaves of the dose.
    float wounds{};
    float radiation{};
    float psy_health{};
    float morale{};
};

// What was done to the body since its last step and is taken in by the next one.
struct Pending
{
    float health{};
    float power{};
    float radiation{};
    float psy_health{};
    float morale{};
};

// The body of a creature. Everything from 0 to 1.
struct State
{
    float health{1.f};
    float health_max{1.f};
    float power{1.f};
    float power_max{1.f};
    float radiation{};
    float psy_health{1.f};
    float morale{1.f};

    Pending pending;
    Rates rates;
    // One for a bone.
    xr_vector<CWound> wounds;
    // The real time until which nothing takes his health: he has just outlived what had to kill him.
    float spared_until{};

    // The mean size of the wounds.
    [[nodiscard]] float bleeding() const;
    void change_health(float value, bool harmed) { pending.health += harmed || value > 0.f ? value : 0.f; }
    // One that has closed stays, marked, until those who show it have let it go.
    void close_wounds(float by, float least);
};

// What does not change with time.
struct Nature
{
    // A wound smaller than this is closed.
    float least_wound{};
    // More health than this outlives a blow that had to kill, with the last chance left and spared for these real seconds.
    float outlives_from{};
    float last_chance{};
    float spared_for{};
};

using Medicines = xr_map<EBoostParams, SBooster>;

// A booster of a module: it has a name of its own, gives several things at once and works beside the medicines and others.
struct NamedMedicine
{
    shared_str name;
    float left{}, whole{}; // real seconds
    xr_vector<std::pair<EBoostParams, float>> gives;
};

// What the player's body asks for and is given besides.
struct Needs
{
    float satiety{1.f};
    float alcohol{};
    // Power by a game second for one who has eaten, without what boosters add.
    float satiety_power{};
    Medicines medicines;
    xr_vector<NamedMedicine> named;
    std::array<float, eBoostMaxCount> by_scripts{}; // of each type, for as long as they please
    xr_vector<shared_str> ended; // those of them whose time is over, until somebody takes note
    SMedicineInfluenceValues taken;
};

struct Hunger
{
    // Lost by a game second.
    float satiety{};
    // Health by a game second: gained above the critical satiety, lost below it.
    float health{};
    float critical{};
};

// A thing worn on the belt or on the body, as it is by now. By a game second.
struct Worn
{
    float bleeding{};
    float health{};
    float power{};
    float satiety{};
    float radiation{};
};

struct Around
{
    // Real seconds.
    float now{};
    // Game seconds in a real one, and how much faster the things of the player act than the game goes now: their rates are
    // meant for its usual pace.
    float time_factor{1.f};
    float item_pace{1.f};
    bool harmed{true};
    // Hunger and satiety count.
    bool starves{true};
    std::span<const Worn> worn;
};

// `own` with all that is given of this type now: by medicines, by boosters of modules and by scripts.
[[nodiscard]] float boosted(const Needs& needs, EBoostParams type, float own = 0.f);
[[nodiscard]] Rates boosted(const Needs& needs, Rates own);
// What all of them take off a hit, by HitKind::boosters.
[[nodiscard]] combat::Boosters boosted_against(const Needs& needs, ALife::EHitType hit);

void take(State& body, const SMedicineInfluenceValues& what, float share, float least_wound, bool harmed);
void take(State& body, Needs& needs, const SMedicineInfluenceValues& what, float share, float least_wound, bool harmed);
// Acts over its time. What is left of the one before goes on together with it.
void take_slowly(Needs& needs, const SMedicineInfluenceValues& what);
void wear(State& body, Needs& needs, const Nature& nature, const Around& around, float dt);
void digest(State& body, Needs& needs, const Hunger& hunger, const Around& around, float dt);
// Boosters whose time is over are gone.
void wear_off(Needs& needs, const Around& around, float dt);

// A short stretch of time, `dt` game seconds, for any creature.
void pass(State& body, const Rates& rates, const Nature& nature, const Around& around, float dt);
// And for the player.
void pass(State& body, Needs& needs, const Nature& nature, const Hunger& hunger, const Around& around, float dt);

// Time that passed at once - a sleep, a skip by a script - in short steps, until its end or his: each medicine works for as
// long as it lasts, wounds close as they bleed, and what is worn acts all the way.
void pass_long(
    State& body, Needs& needs, const Nature& nature, const Hunger& hunger, const Around& around, float seconds);

enum class Threat : u8
{
    None,
    Radiation,
    Bleeding,
    Hunger,
    Surroundings,
};

struct Forecast
{
    // On the way; 0 or below is death.
    float least_health{1.f};
    // Game seconds into the stretch, negative when he lives through it.
    float death_at{-1.f};
    // Took the most health.
    Threat cause{Threat::None};
};

// What the surroundings do to him where he lies, by a game second.
struct Exposure
{
    float radiation{};
    float psy_health{};
    float health{};
};

// The same steps on a copy.
[[nodiscard]] Forecast forecast(State body, Needs needs, const Nature& nature, const Hunger& hunger, const Around& around,
    const Exposure& exposure, float seconds);
} // namespace vitals
