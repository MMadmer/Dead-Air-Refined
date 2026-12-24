// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level_air.h"

#include "Level.h"

#include "xrAssets/Lane.h"
#include "xrCDB/xrCDB.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <cmath>
#include <memory>

namespace LevelAir
{
namespace
{
xr_vector<std::unique_ptr<Nav::AirSpace>> spaces;
xr_vector<const CFlightRoute*> in_flight;
xr_vector<u32> wanted;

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
        const Fbox box = m_space.box_of(m_column);
        Fvector centre, half;
        box.getcenter(centre);
        box.getradius(half);
        CDB::COLLIDER around;
        around.box_query(0, &m_level, centre, half);

        // A body flies through what lets one through. It does not dive, and a wall that stops nobody but the player is none.
        xr_vector<Nav::AirTriangle> triangles;
        triangles.reserve(around.r_count());
        for (const CDB::RESULT& face : *around.r_get())
        {
            const Flags32& flags = GMLib.GetMaterialByIdx(u16(face.material))->Flags;
            if (flags.test(SGameMtl::flActorObstacle) || (flags.test(SGameMtl::flPassable) && !flags.test(SGameMtl::flLiquid)))
                continue;
            triangles.push_back({face.verts[0], face.verts[1], face.verts[2]});
        }
        m_air = m_space.make(m_column, triangles);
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
} // namespace LevelAir
