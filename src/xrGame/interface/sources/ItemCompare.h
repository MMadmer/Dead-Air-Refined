// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Things of one kind compared with each other, the winner decided by weights rather than by a count of won rows. What a
// kind is compared on, how much each parameter counts to keep the thing and to sell it, and how much each part of a weapon
// matters is data: configs\dead_air_x64_item_compare.ltx, then every configs\item_compare_*.ltx a mod ships, in name order
// (a line replaces the line of that name; "remove" takes it out).
#pragma once

#include "base/alife_space.h"

#include <functional>
#include <optional>

class CInventoryItem;

namespace item_compare
{
enum class EKind : u8
{
    None,
    Firearm,
    Melee,
    Outfit,
    Helmet,
    Backpack,
    Artefact,
    Ammo,
    Grenade,
    Addon,
    Detector,
    Food,
    Medicine,
    Misc,
    Count
};

enum EProfile : u8
{
    Use, // the one to keep
    Sale, // the one to sell
    ProfileCount
};

struct SParam
{
    shared_str id;
    shared_str caption; // a string id
    // an engine source (condition, damage, prot_burn, ...), key:<line of the item's section>, or
    // script:<module>.<function> called with the item's game object
    shared_str source;
    float weight[ProfileCount]{};
    float scale{1.0f}; // what is shown is value * scale
    shared_str format; // num, int, pct, kg, money, sec, mps, deg, yes, faults
    bool higher{true}; // a bigger value is better
};

struct SCell
{
    float value{}; // what the score reads
    float shown{}; // what the row shows: a fault count where the score reads the penalty
    float norm{}; // 0..1 of the best
    bool known{};
};

struct SResult
{
    EKind kind{EKind::None};
    xr_vector<const SParam*> rows; // the parameters some item has
    xr_vector<xr_vector<SCell>> cells; // [row][item]
    xr_vector<float> score; // [item]: 0..100
    float weight_sum{};
    int winner{-1};
};

using price_function = std::function<u32(CInventoryItem&)>;

EKind kind_of(CInventoryItem& thing);
// the most items one comparison takes
u32 max_items();
SResult evaluate(const xr_vector<CInventoryItem*>& items, EProfile profile, const price_function& price);
xr_string format_value(const SParam& param, float shown);
// The worst of its kind the Zone has: what a guard is measured by.
float zone_max(ALife::EHitType type);
// What a suit or a helmet guards from, 1 for the worst the Zone has. None: the thing guards from nothing.
std::optional<float> guard_share(CInventoryItem& item, ALife::EHitType type);
// read the data again on the next use
void reset();
} // namespace item_compare
