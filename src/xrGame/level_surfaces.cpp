// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level_surfaces.h"

#include "Level.h"
#include "level_faces.h"

#include "xrAssets/Lane.h"

#include <cmath>
#include <memory>

namespace LevelSurfaces
{
namespace
{
constexpr size_t Room = 24u << 20; // bytes of tiles for each size of body

xr_vector<std::unique_ptr<Nav::SurfaceSpace>> spaces;
xr_vector<u32> wanted;

class TileWork final : public Assets::Work
{
    Nav::SurfaceSpace& m_space;
    const CDB::MODEL& m_level;
    const u32 m_tile;
    std::shared_ptr<const Nav::SurfaceTile> m_surfaces;

public:
    TileWork(Nav::SurfaceSpace& space, const CDB::MODEL& level, const u32 tile) : m_space(space), m_level(level), m_tile(tile) {}

    void load() override
    {
        // Nobody walks on water, and what crawls goes through leaves like everybody.
        m_surfaces = m_space.make(m_tile, LevelFaces::in(m_level, m_space.box_of(m_tile), LevelFaces::Water::LetsThrough));
    }

    bool finish() override
    {
        m_space.adopt(m_tile, std::move(m_surfaces));
        return true;
    }
};
} // namespace

const Nav::SurfaceSpace& of(const float radius)
{
    // Bodies of about one size share their surfaces.
    const float size = std::ceil(radius * 10.f) / 10.f;
    for (const auto& space : spaces)
        if (space->radius() == size)
            return *space;
    return *spaces.emplace_back(std::make_unique<Nav::SurfaceSpace>(Level().ObjectSpace.GetBoundingVolume(), size, Room));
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
        for (const u32 tile : wanted)
            Assets::lane().add(std::make_unique<TileWork>(*space, *Level().ObjectSpace.GetStaticModel(), tile),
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
        Msg("* Surfaces of the level: a body of %.1f m, cells of %.2f m, %u tiles, %zu KB", 2.f * space->radius(),
            space->grid().cell, space->known(), space->memory() >> 10);
    spaces.clear();
}
} // namespace LevelSurfaces
