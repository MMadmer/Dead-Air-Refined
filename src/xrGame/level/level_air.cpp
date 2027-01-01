// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/level_air.h"

#include "level/level_tiles.h"

#include "xrXms/xms_level_things.h"

#include <cmath>
#include <memory>
#include "object/Level.h"
#include "level/level_faces.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/AirSpace.h"

namespace LevelAir
{
namespace
{
// What flies does not dive.
CLevelTiles<Nav::AirSpace> spaces(LevelFaces::Water::Stops);
xr_vector<const CFlightRoute*> in_flight;

struct KnownPerch
{
    Perch perch;
    bool taken{};
};
xr_vector<KnownPerch> known_perches;
} // namespace

const Nav::AirSpace& of(const Nav::AirBody& body)
{
    // Bodies of about one size share their air.
    const auto rounded = [a_metre = g_level_ways->air_sizes](const float size) { return std::ceil(size * a_metre) / a_metre; };
    const Nav::AirBody size{rounded(body.radius), rounded(body.half_height)};
    return spaces.of([&](const Nav::AirSpace& space) { return space.body() == size; },
        [&] { return std::make_unique<Nav::AirSpace>(Level().ObjectSpace.GetBoundingVolume(), size, g_level_ways->room_in_bytes()); });
}

void changed(const Fbox& box) { spaces.changed(box); }

void update()
{
    spaces.update(g_level_ways->air_columns, [](const Nav::AirSpace& space, const u32 column) {
        return [&space, column](const auto& faces) { return space.make(column, faces); };
    });
}

void unload()
{
    known_perches.clear();
    spaces.unload([](const Nav::AirSpace& space) {
        Msg("* Air of the level: a body of %.2f x %.2f m, voxels of %.1f m, %u columns, %zu KB", 2.f * space.body().radius,
            2.f * space.body().half_height, space.voxel(), space.known(), space.memory() >> 10);
    });
}

void take_off(const CFlightRoute& flight) { in_flight.push_back(&flight); }
void land(const CFlightRoute& flight) { std::erase(in_flight, &flight); }
std::span<const CFlightRoute* const> flights() { return in_flight; }

void set_perches(const std::span<const XMS::LevelLink> links)
{
    known_perches.clear();
    for (const XMS::LevelLink& link : links)
        if (link.kind == XMS::ELevelLink::Takeoff && link.both)
            known_perches.push_back({{link.position, link.to}});
}

u32 take_perch(const Fvector& about, const float within)
{
    u32 found = NoPerch, met = 0;
    for (u32 id = 0; id < known_perches.size(); ++id)
        if (!known_perches[id].taken && known_perches[id].perch.seat.distance_to(about) <= within && !::Random.randI(++met))
            found = id;
    if (found != NoPerch)
        known_perches[found].taken = true;
    return found;
}

const Perch& perch(const u32 id) { return known_perches[id].perch; }

void leave_perch(const u32 id)
{
    // Who sat there may outlive the level.
    if (id < known_perches.size())
        known_perches[id].taken = false;
}
} // namespace LevelAir
