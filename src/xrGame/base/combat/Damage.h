// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a hit does to a body: how much of it passes the armour and what is left for the flesh. Functions of numbers and flat
// tables alone; the objects of the game fill the tables, call these and answer for everything else a hit means.
#pragma once

#include "Common/world/HitType.h"
#include "xrCore/xrCore.h"
#include "xrCore/Animation/Bone.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <memory>

namespace combat
{
// What is known of every bone of a body. A hit that names no bone, or one the body lacks, meets the word on the rest.
template <typename Entry>
struct BoneTable
{
    xr_vector<Entry> bones;
    Entry rest;

    const Entry& of(u16 bone) const { return bone < bones.size() ? bones[bone] : rest; }
};

struct BoneDamage
{
    float hit{1.f};
    float wound{1.f};
    // Of an aimed shot; nothing means that it is a shot like any other.
    float aimed{};
    // Which of the body's damage motions answers.
    float motion{1.f};

    float share(bool aimed_shot) const { return aimed_shot && aimed ? aimed : hit; }
};

struct BoneArmour
{
    float protection{1.f};
    float armour{};
    bool passes_bullet{};
    // The bone has a word of its own and does not follow the one on the rest.
    bool named{};
};

// Tables that many bodies have in common: made for the first that asks, gone with the last.
template <typename Key, typename Table>
class SharedTables
{
    std::map<Key, std::weak_ptr<const Table>> m_tables;

public:
    template <typename Make>
    std::shared_ptr<const Table> get(const Key& key, Make&& make)
    {
        if (const auto known = m_tables.find(key); known != m_tables.end())
            if (auto table = known->second.lock())
                return table;

        std::erase_if(m_tables, [](const auto& entry) { return entry.second.expired(); });
        auto table = std::make_shared<const Table>(make());
        m_tables[key] = table;
        return table;
    }
};

// A hit on its way to the flesh.
struct Load
{
    float power{};
    float piercing{};
    ALife::EHitType type{ALife::eHitTypeMax};
    u16 bone{BI_NONE};
    bool wounds{true}; // what is worn alone keeps a wound away, a vest and a hide do not
    float worn_share{1.f}; // of the protection of what is worn, for hits other than a bullet
};

// How an armour counts, by the word its section uses; every one of them is in use by content.
enum HitFractionType : u8
{
    // The armour takes a part of the power away, by the bone.
    HitFraction,
    // The next two differ in what the interface shows. A bullet that beats the bone's armour keeps its power, any other
    // brings the least share of it; other hits lose the protection of the whole.
    HitFractionActorCS,
    // A character's vest: what the bullet has beyond the armour is the share of the power that comes through.
    HitFractionNPC,
    HitFractionActorCOP,
};

// The vest a character's model wears. Only bullets meet it.
struct Vest
{
    float armour{};
    float least_share{};
    HitFractionType rule{HitFractionNPC};
    // HitFraction by the formula of Clear Sky, for its materials and newer ones.
    bool shares{true};
    // The one who wears it lies wounded: a bullet finishes him.
    bool finishes{};
};

// `rank` is the share of any hit that a character of its rank takes.
void through_vest(Load& load, float rank, const Vest* vest);

// The hide of a monster.
void through_hide(Load& load, float armour, float least_share);

// A suit or a helmet as it is at the hit.
struct Worn
{
    HitFractionType rule{HitFractionActorCOP};
    float least_share{};
    // Of the bone, new, and what the wear leaves of it.
    float armour{};
    float condition{1.f};
    // Against the type of the hit: of the bone for HitFraction, of the whole for the rest of the rules.
    float protection{};
    // Covers only the bones it has armour for; a suit covers everything.
    bool only_named{};
};

// Returns whether the thing wears down by the hit.
bool through_worn(Load& load, const Worn& worn);

// What a type of hit is for the flesh.
struct HitKind
{
    enum Harm : u8
    {
        Unknown,
        Health,
        // Takes the health of the mind besides.
        Mind,
        Radiation,
    };

    Harm harm{Unknown};
    // The immunity that answers and the boosters that help it.
    ALife::EHitType immunity{ALife::eHitTypeMax};
    ALife::EHitType boosters{ALife::eHitTypeMax};
    // Boosters take a part of the power away besides, before the immunity counts.
    bool dampened{};
    // The place that was hit counts.
    bool by_bone{};
    bool wounds{};
};

const HitKind& hit_kind(ALife::EHitType type);

// What boosters add to a body, by HitKind::boosters.
struct Boosters
{
    std::array<float, ALife::eHitTypeMax> immunity{};
    std::array<float, ALife::eHitTypeMax> dampening{};
};

struct Flesh
{
    // Of the hit's type, without what the boosters give.
    float immunity{1.f};
    float dampening{};
    float health_share{1.f};
    float bone_share{1.f};
};

struct Harm
{
    // What came through to the flesh, by the immunity; the power, the radiation and the wound are counted by it.
    float power{};
    float health{};
    bool wounds{};
};

Harm harm(const Load& load, const Flesh& flesh);
} // namespace combat
