// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Ground.h"

#include "xrCore/Tuning.h"

#include <cmath>

namespace crowd
{
namespace
{
constexpr u32 most_steps = 32;

// configs\engine\crowds.ltx
struct GroundRules
{
    float storey; // metres: farther up or down it is another floor of the house

    void Read(const Tuning::Section& in) { in(storey, "storey"); }
};
const Tuning::Table<GroundRules> g_ground{"engine_crowds_ground"};
} // namespace

Stand stand(const Nav::Floor& floor, u32 node, const Fvector& place)
{
    const auto under = [&]() -> Stand {
        const u32 found = floor.node_under(place);
        return found == Nav::Floor::None ? Stand{found, place} : Stand{found, {place.x, floor.height(found, place), place.z}, true};
    };
    if (!_valid(place))
        return {Nav::Floor::None, place};
    if (node == Nav::Floor::None || !floor.holds(node))
        return under();

    constexpr float edge = 0.01f;
    const float half = floor.cell() * 0.5f;
    Fvector at = place;
    bool is_open = true;
    for (u32 step = 0;; ++step)
    {
        const Fvector middle = floor.place_of(node);
        const float x = at.x - middle.x, z = at.z - middle.z;
        const float over_x = std::abs(x) - half, over_z = std::abs(z) - half;
        if (std::max(over_x, over_z) <= 0)
            break;
        // That is no walk any more: he was put there.
        if (step == most_steps)
            return under();
        const bool is_x = over_x > over_z;
        const u32 next = floor.neighbours(node)[is_x ? (x < 0 ? 0 : 2) : (z > 0 ? 1 : 3)];
        if (next != Nav::Floor::None)
        {
            node = next;
            continue;
        }
        (is_x ? at.x : at.z) = is_x ? middle.x + std::copysign(half - edge, x) : middle.z + std::copysign(half - edge, z);
        is_open = false;
    }
    at.y = floor.height(node, at);
    if (std::abs(at.y - place.y) > g_ground->storey)
        if (const Stand other = under(); other.node != Nav::Floor::None && std::abs(other.place.y - place.y) < std::abs(at.y - place.y))
            return other;
    return {node, at, is_open};
}

Fvector normal_at(const Nav::Floor& floor, const u32 node, const Fvector& place)
{
    constexpr float step = 0.1f;
    const float here = floor.height(node, place);
    const float x = floor.height(node, {place.x + step, place.y, place.z}) - here, z = floor.height(node, {place.x, place.y, place.z + step}) - here;
    return Fvector{-x, step, -z}.normalize();
}

bool is_straight(const Nav::Floor& floor, u32 node, const Fvector& place, const u32 there, const Fvector& to)
{
    const float half = floor.cell() * 0.5f;
    const float x = to.x - place.x, z = to.z - place.z;
    for (u32 step = 0; node != there; ++step)
    {
        if (step == most_steps)
            return false;
        // The side of the node the line leaves it by.
        const Fvector middle = floor.place_of(node);
        const float after_x = x == 0 ? flt_max : (middle.x + std::copysign(half, x) - place.x) / x;
        const float after_z = z == 0 ? flt_max : (middle.z + std::copysign(half, z) - place.z) / z;
        node = floor.neighbours(node)[after_x < after_z ? (x < 0 ? 0 : 2) : (z > 0 ? 1 : 3)];
        if (node == Nav::Floor::None)
            return false;
    }
    return true;
}
} // namespace crowd
