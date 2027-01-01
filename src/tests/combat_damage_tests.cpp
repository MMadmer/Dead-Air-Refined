// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The damage of release 1.6.8, branch by branch as its Hit functions had it, against combat::through_* and combat::harm. A
// number that content or a script reads may not change in its last bit. Whether a hit wounds is apart: a vest and a hide
// stop a bullet, but not the wound.
#include "xrCore/xrCore.h"

#include "xrGame/base/alife_space.h"
#include "xrGame/base/combat/Damage.h"

#include "check.h"

#include <initializer_list>

namespace
{
using namespace ALife;
using combat::Load;

struct Outcome
{
    float power;
    bool wounds;
    bool wears;
};

// CAI_Stalker::Hit
Outcome released_vest(Load hit, float rank, bool dressed, float armour, float share, bool npc, bool newer, bool wounded)
{
    float hit_power = hit.power * rank;
    if (dressed && hit.type == eHitTypeFireWound)
    {
        const float ap = hit.piercing;
        if (wounded)
        {
            hit_power = 1000.f;
        }
        else if (npc)
        {
            if (!fis_zero(armour, EPS))
            {
                if (ap > armour)
                {
                    float d_hit_power = (ap - armour) / ap;
                    if (d_hit_power < share)
                        d_hit_power = share;
                    hit_power *= d_hit_power;
                }
                else
                {
                    hit_power *= share;
                }
            }
        }
        else if (newer)
        {
            if (ap > EPS && ap > armour)
            {
                const float d_ap = ap - armour;
                hit_power *= (d_ap / ap);
                if (hit_power < share)
                    hit_power = share;
                if (hit_power < 0.0f)
                    hit_power = 0.0f;
            }
            else
            {
                hit_power *= share;
            }
        }
        else
        {
            const float reduced = hit.power - armour;
            hit_power = reduced < hit.power * share ? hit.power * share : reduced;
        }
    }
    return {hit_power, true, false};
}

// CBaseMonster::Hit
Outcome released_hide(Load hit, float armour, float share)
{
    float hit_power = hit.power;
    if (hit.type == eHitTypeFireWound)
    {
        const float ap = hit.piercing;
        if (!fis_zero(armour, EPS) && ap > armour)
        {
            float d_hit_power = (ap - armour) / ap;
            if (d_hit_power < share)
                d_hit_power = share;
            hit_power *= d_hit_power;
        }
        else
        {
            hit_power *= share;
        }
    }
    return {hit_power, true, false};
}

// CCustomOutfit::HitThroughArmor and CHelmet::HitThroughArmor
Outcome released_worn(Load hit, const combat::Worn& worn)
{
    const float hit_power = hit.power;
    float result = hit_power;
    bool add_wound = true;
    if (worn.rule == combat::HitFraction)
    {
        if (hit.type == eHitTypeFireWound)
        {
            const float armour = worn.armour * worn.condition * (1 - hit.piercing);
            result -= armour;
            if (result < hit_power * worn.least_share)
                result = hit_power * worn.least_share;
        }
        else
        {
            result -= worn.protection;
        }
        return {result, add_wound, true};
    }

    const float ba = hit.bone == BI_NONE ? -1.0f : worn.armour;
    if (worn.only_named && hit.bone != BI_NONE && ba <= 0.0f)
        return {result, add_wound, false};

    if (hit.type == eHitTypeFireWound)
    {
        if (ba < 0.0f)
            return {result, add_wound, false};
        const float armour = ba * worn.condition;
        if (!(hit.piercing > armour))
        {
            result *= worn.least_share;
            add_wound = false;
        }
    }
    else
    {
        result -= worn.protection;
        if (result < 0.0f)
            result = 0.0f;
    }
    return {result, add_wound, true};
}

// CEntityCondition::ConditionHit
combat::Harm released_flesh(Load hit, const combat::Flesh& flesh)
{
    float hit_power = hit.power;
    bool add_wound = hit.wounds;
    float health = 0.f;
    switch (hit.type)
    {
    case eHitTypeTelepatic:
    case eHitTypeChemicalBurn:
        hit_power -= flesh.dampening;
        if (hit_power < 0.f)
            hit_power = 0.f;
        hit_power *= flesh.immunity;
        health = hit_power * flesh.health_share;
        add_wound = false;
        break;
    case eHitTypeRadiation:
        hit_power -= flesh.dampening;
        if (hit_power < 0.f)
            hit_power = 0.f;
        hit_power *= flesh.immunity;
        add_wound = false;
        break;
    case eHitTypeLightBurn:
    case eHitTypeBurn:
    case eHitTypeShock:
    case eHitTypeStrike:
    case eHitTypePhysicStrike:
        hit_power *= flesh.immunity;
        health = hit_power * flesh.health_share;
        add_wound = false;
        break;
    case eHitTypeExplosion:
        hit_power *= flesh.immunity;
        health = hit_power * flesh.health_share;
        break;
    case eHitTypeFireWound:
    case eHitTypeWound:
        hit_power *= flesh.immunity;
        health = hit_power * flesh.health_share * flesh.bone_share;
        break;
    default: CHECK(false); break;
    }
    return {hit_power, health, add_wound};
}

bool same(const Load& load, const Outcome& released)
{
    return load.power == released.power && load.wounds == released.wounds;
}

// Every type of hit with powers and piercings on both sides of every armour, a third of them on the round numbers that
// configs hold.
template <typename Try>
void every_hit(Try&& attempt)
{
    tests::Random random;
    const auto some = [&](std::initializer_list<float> round, float high)
    {
        const float roll = random(0.f, 3.f);
        return roll < 1.f ? round.begin()[size_t(roll * round.size())] : random(0.f, high);
    };
    for (u32 type = 0; type < eHitTypeMax; ++type)
        for (int n = 0; n < 20000; ++n)
        {
            Load load;
            load.type = EHitType(type);
            load.power = some({0.f, .3f, 1.f, 2.5f}, 3.f);
            load.piercing = some({0.f, .05f, .5f, 1.f}, 1.f);
            load.bone = n % 16 ? u16(n % 47) : BI_NONE;
            attempt(load, some);
        }
}
} // namespace

TEST(combat_damage, a_vest_takes_what_it_took)
{
    every_hit([](const Load& hit, auto&& some)
    {
        const float armour = some({0.f, .05f, .5f, -.1f}, 1.f);
        // The released share divided by the piercing: without any, an armour below nothing gave an infinite power.
        if (armour < 0.f && hit.piercing == 0.f)
            return;
        const float share = some({0.f, .1f, .35f, 1.f}, 1.f);
        const float rank = some({1.f, .8f}, 1.5f);
        for (const bool npc : {false, true})
            for (const bool newer : {false, true})
                for (const bool wounded : {false, true})
                {
                    const combat::Vest vest{armour, share, npc ? combat::HitFractionNPC : combat::HitFraction, newer, wounded};
                    for (const bool dressed : {false, true})
                    {
                        Load load = hit;
                        combat::through_vest(load, rank, dressed ? &vest : nullptr);
                        CHECK(same(load, released_vest(hit, rank, dressed, armour, share, npc, newer, wounded)),
                            "type %u power %g piercing %g armour %g share %g", hit.type, hit.power, hit.piercing, armour, share);
                    }
                }
    });
}

TEST(combat_damage, a_hide_takes_what_it_took)
{
    every_hit([](const Load& hit, auto&& some)
    {
        const float armour = some({0.f, .05f, .5f}, 1.f);
        const float share = some({0.f, .1f, .5f, 1.f}, 1.f);
        Load load = hit;
        combat::through_hide(load, armour, share);
        CHECK(same(load, released_hide(hit, armour, share)), "type %u power %g piercing %g armour %g share %g", hit.type,
            hit.power, hit.piercing, armour, share);
    });
}

TEST(combat_damage, a_suit_and_a_helmet_take_what_they_took)
{
    every_hit([](const Load& hit, auto&& some)
    {
        combat::Worn worn;
        worn.least_share = some({0.f, .1f, .35f, 1.f}, 1.f);
        worn.armour = some({0.f, .05f, .5f, -.1f}, 1.f);
        worn.condition = some({0.f, .5f, 1.f}, 1.f);
        worn.protection = some({0.f, .3f, 1.f}, 1.5f);
        for (const auto rule : {combat::HitFraction, combat::HitFractionActorCS, combat::HitFractionNPC, combat::HitFractionActorCOP})
            for (const bool helmet : {false, true})
            {
                worn.rule = rule;
                worn.only_named = helmet;
                Load load = hit;
                const bool wears = combat::through_worn(load, worn);
                const Outcome released = released_worn(hit, worn);
                CHECK(same(load, released) && wears == released.wears,
                    "rule %u helmet %d type %u bone %u power %g piercing %g armour %g", rule, helmet, hit.type, hit.bone,
                    hit.power, hit.piercing, worn.armour);
            }
    });
}

TEST(combat_damage, only_what_is_worn_keeps_a_wound_away)
{
    const Load shot{.power = 1.f, .piercing = 0.1f, .type = eHitTypeFireWound, .bone = 3};
    const combat::Flesh flesh;

    Load load = shot;
    combat::through_hide(load, 0.5f, 0.2f);
    CHECK_NEAR(load.power, 0.2f, 1e-6f);
    CHECK(combat::harm(load, flesh).wounds);

    const combat::Vest vest{.armour = 0.5f, .least_share = 0.2f};
    load = shot;
    combat::through_vest(load, 1.f, &vest);
    CHECK_NEAR(load.power, 0.2f, 1e-6f);
    CHECK(combat::harm(load, flesh).wounds);

    combat::through_worn(load, {.least_share = 0.2f, .armour = 0.5f});
    CHECK(!combat::harm(load, flesh).wounds);

    load = shot;
    load.type = eHitTypeBurn;
    CHECK(!combat::harm(load, flesh).wounds);
}

TEST(combat_damage, a_suit_softens_a_fall_by_a_share_of_what_it_takes_from_a_strike)
{
    combat::Worn worn;
    worn.protection = 0.4f;
    for (const auto rule : {combat::HitFraction, combat::HitFractionActorCOP})
    {
        worn.rule = rule;
        Load fall{0.5f, 0.f, eHitTypeStrike, BI_NONE, true, 0.25f};
        combat::through_worn(fall, worn);
        CHECK_NEAR(fall.power, 0.4f, 1e-6f);
    }
}

TEST(combat_damage, a_type_is_read_by_the_name_it_has)
{
    for (u32 type = 0; type < eHitTypeMax; ++type)
        CHECK(g_tfString2HitType(g_cafHitType2String(EHitType(type))) == type, "type %u", type);
    CHECK(g_tfString2HitType("Fire_Wound") == eHitTypeFireWound);
}

TEST(combat_damage, flesh_loses_what_it_lost)
{
    CHECK(combat::hit_kind(eHitTypeWound_2).harm == combat::HitKind::Unknown);
    CHECK(combat::hit_kind(eHitTypeMax).harm == combat::HitKind::Unknown);
    // The boosters and the immunities a type answers to.
    CHECK(combat::hit_kind(eHitTypeLightBurn).immunity == eHitTypeBurn);
    CHECK(combat::hit_kind(eHitTypePhysicStrike).immunity == eHitTypePhysicStrike);
    CHECK(combat::hit_kind(eHitTypePhysicStrike).boosters == eHitTypeStrike);

    every_hit([](Load hit, auto&& some)
    {
        if (hit.type == eHitTypeWound_2)
            return;
        const combat::Flesh flesh{some({0.f, 1.f, -.2f}, 2.f), some({0.f, .1f}, .5f), some({0.f, 1.f}, 2.f), some({0.f, 1.f, 5.f}, 8.f)};
        for (const bool wounds : {false, true})
        {
            hit.wounds = wounds;
            const combat::Harm harm = combat::harm(hit, flesh);
            const combat::Harm released = released_flesh(hit, flesh);
            CHECK(harm.power == released.power && harm.health == released.health && harm.wounds == released.wounds,
                "type %u power %g", hit.type, hit.power);
        }
    });
}

TEST(combat_damage, a_bone_without_a_word_follows_the_rest)
{
    combat::BoneTable<combat::BoneDamage> table;
    table.rest = {.5f, .25f};
    table.bones = {{2.f, 3.f, 0.f, 1.f}, {2.f, 3.f, 4.f, 0.f}};
    CHECK(table.of(BI_NONE).hit == .5f && table.of(7).wound == .25f);
    CHECK(table.of(BI_NONE).share(true) == .5f);
    // An aimed shot has a share of its own where the section gives one.
    CHECK(table.of(0).share(true) == 2.f && table.of(1).share(true) == 4.f && table.of(1).share(false) == 2.f);
}

TEST(combat_damage, tables_are_shared_while_somebody_holds_them)
{
    combat::SharedTables<int, int> tables;
    int made = 0;
    const auto make = [&] { return ++made; };
    const auto first = tables.get(1, make);
    auto second = tables.get(2, make);
    CHECK(tables.get(1, make) == first && made == 2);
    second.reset();
    CHECK(*tables.get(2, make) == 3);
}
