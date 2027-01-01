// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of weapons that more than one file asks for (docs/dead-air/DATA.md): the bones of their models and what the
// faults of their parts do.
#pragma once

#include "xrCore/Tuning.h"

#include <bit>

struct WeaponBones
{
    shared_str scope, silencer;
    std::array<shared_str, 2> launcher; // the second where a model has no first
    shared_str grenade;

    void Read(const Tuning::Section& in)
    {
        in(scope, "scope");
        in(silencer, "silencer");
        in(launcher, "launcher");
        in(grenade, "grenade");
    }
};
inline const Tuning::Table<WeaponBones> g_weapon_bones{"engine_weapon_bones"};

// Fault ids (string id = bit + 1), never bits: a section's condition_avail is tested by id while
// the fault mask stores id - 1. That asymmetry is the original x86 build's and every stock mask
// was authored against it (CWeaponMagazined::AddConditionFault keeps it).
inline constexpr u32 weapon_fault_bit(u32 id) { return 1u << (id - 1); }

// How the parts foul and bend.
struct WornParts
{
    xr_vector<u32> fouling, deformation; // ids
    u32 fouling_mask{}, deformation_mask{};
    float fouling_play;
    float deformation_rounds, breakage_rounds;
    float wear_least, wear_times;

    void Read(const Tuning::Section& in)
    {
        const auto take = [&in](xr_vector<u32>& ids, u32& mask, pcstr key) {
            in(ids, key);
            std::erase_if(ids, [](u32 id) { return id < 1 || id > 31; });
            for (const u32 id : ids)
                mask |= weapon_fault_bit(id);
        };
        take(fouling, fouling_mask, "fouling");
        take(deformation, deformation_mask, "deformation");
        in(fouling_play, "fouling_play", 0.f, 1.f);
        in(deformation_rounds, "deformation_rounds");
        in(breakage_rounds, "breakage_rounds");
        in(wear_least, "wear_least", 0.000001f);
        in(wear_times, "wear_times", 0.001f);
    }
};
inline const Tuning::Table<WornParts> g_worn_parts{"engine_worn_parts"};

// What a deformed part that keeps being fired becomes.
struct WornPartsBreak
{
    std::array<u32, 32> into{}; // by the id of the deformed part; 0: it does not break

    void Read(const Tuning::Section& in)
    {
        in.each<u32>([this](pcstr name, const u32& broken) {
            if (const int id = atoi(name); id > 0 && id < int(into.size()) && broken < into.size())
                into[id] = broken;
        });
    }
};
inline const Tuning::Table<WornPartsBreak> g_worn_parts_break{"engine_worn_parts_break"};

// What every fault adds to something.
struct WornPartsEffect
{
    std::array<float, 33> of{}; // by the id

    void Read(const Tuning::Section& in)
    {
        in.each<float>([this](pcstr name, const float& adds) {
            if (const int id = atoi(name); id > 0 && id < int(of.size()))
                of[id] = adds;
        });
    }

    [[nodiscard]]
    float added_to(float sum, u32 faults) const
    {
        for (; faults; faults &= faults - 1)
            sum += of[std::countr_zero(faults) + 1];
        return sum;
    }
};
inline const Tuning::Table<WornPartsEffect> g_worn_parts_misfire{"engine_worn_parts_misfire"};
inline const Tuning::Table<WornPartsEffect> g_worn_parts_spread{"engine_worn_parts_spread"};
inline const Tuning::Table<WornPartsEffect> g_worn_parts_wear{"engine_worn_parts_wear"};

// What a weapon does besides its shots.
struct WeaponInHands
{
    u32 bored_after; // milliseconds
    float scope_blur, open_scope_blur;
    Fvector2 springs_luck;
    float drawn_cases_within; // metres

    void Read(const Tuning::Section& in)
    {
        in(bored_after, "bored_after");
        in(scope_blur, "scope_blur");
        in(open_scope_blur, "open_scope_blur");
        in(springs_luck, "springs_luck");
        in(drawn_cases_within, "drawn_cases_within");
    }
};
inline const Tuning::Table<WeaponInHands> g_weapon_in_hands{"engine_weapon_in_hands"};
