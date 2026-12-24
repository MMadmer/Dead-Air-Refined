// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level_air.h"

#include "Level.h"
#include "level_faces.h"

#include "xrAssets/Lane.h"
#include "xrCore/XMS/xms_level_things.h"

#include <cmath>
#include <memory>

namespace LevelAir
{
namespace
{
xr_vector<std::unique_ptr<Nav::AirSpace>> spaces;
xr_vector<const CFlightRoute*> in_flight;
xr_vector<u32> wanted;

struct KnownPerch
{
    Perch perch;
    bool taken{};
};
xr_vector<KnownPerch> known_perches;

class ColumnWork final : public Assets::Work
{
    Nav::AirSpace& m_space;
    const CDB::MODEL& m_level;
    const u32 m_column;
    std::unique_ptr<const Nav::AirColumn> m_air;

public:
    ColumnWork(Nav::AirSpace& space, const CDB::MODEL& level, const u32 column) : m_space(space), m_level(level), m_column(column) {}

    void load() override
    {
        // What flies does not dive.
        m_air = m_space.make(m_column, LevelFaces::in(m_level, m_space.box_of(m_column), LevelFaces::Water::Stops));
    }

    bool finish() override
    {
        m_space.adopt(m_column, std::move(m_air));
        return true;
    }
};
} // namespace

const Nav::AirSpace& of(const Nav::AirBody& body)
{
    // Bodies of about one size share their air.
    const auto rounded = [](const float size) { return std::ceil(size * 4.f) / 4.f; };
    const Nav::AirBody size{rounded(body.radius), rounded(body.half_height)};
    for (const auto& space : spaces)
        if (space->body() == size)
            return *space;
    return *spaces.emplace_back(std::make_unique<Nav::AirSpace>(Level().ObjectSpace.GetBoundingVolume(), size));
}

void changed(const Fbox& box)
{
    for (const auto& space : spaces)
        space->changed(box);
}

void update()
{
    for (const auto& space : spaces)
    {
        space->take_wanted(wanted);
        for (const u32 column : wanted)
            Assets::lane().add(std::make_unique<ColumnWork>(*space, *Level().ObjectSpace.GetStaticModel(), column),
                {.priority = Assets::Priority::Announced, .owner = &spaces});
    }
}

void unload()
{
    known_perches.clear();
    if (spaces.empty())
        return;
    Assets::lane().drop_of(&spaces);
    {
        // What a loader holds reads the level and its space.
        const Assets::Lane::Pause idle(Assets::lane());
    }
    for (const auto& space : spaces)
        Msg("* Air of the level: a body of %.2f x %.2f m, voxels of %.1f m, %u columns, %zu KB", 2.f * space->body().radius,
            2.f * space->body().half_height, space->voxel(), space->known(), space->memory() >> 10);
    spaces.clear();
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
