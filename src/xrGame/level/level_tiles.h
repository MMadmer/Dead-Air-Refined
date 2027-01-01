// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What ways are found by on the level that is up: a space for each size of body, whose tiles (xrNav/TileStore.h) are made
// on the loaders' lane out of the level's collision as somebody asks for them.
#pragma once

#include "object/Level.h"
#include "level/level_faces.h"

#include "xrAssets/Lane.h"
#include "xrCore/Tuning.h"

#include <memory>
#include <type_traits>
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"

// configs\engine\level_ways.ltx
struct LevelWays
{
    u32 room; // megabytes
    u32 air_columns, road_tiles, surface_tiles;
    float air_sizes, surface_sizes;
    float mended_for, woken_within;

    void Read(const Tuning::Section& in)
    {
        in(room, "room", 1, 4096);
        in(air_columns, "air_columns", 1);
        in(air_sizes, "air_sizes", 0.01f);
        in(road_tiles, "road_tiles", 1);
        in(surface_tiles, "surface_tiles", 1);
        in(surface_sizes, "surface_sizes", 0.01f);
        in(mended_for, "mended_for");
        in(woken_within, "woken_within");
    }

    // What the tiles of one size of body may take, in bytes.
    size_t room_in_bytes() const { return size_t(room) << 20; }
};
inline const Tuning::Table<LevelWays> g_level_ways{"engine_level_ways"};

template <typename Space>
class CLevelTiles
{
public:
    explicit CLevelTiles(const LevelFaces::Water water) : m_water(water) {}

    // The space that `is_it`, or the one `make` makes. It lives as long as the level.
    template <typename IsIt, typename Make>
    const Space& of(const IsIt& is_it, const Make& make)
    {
        for (const std::unique_ptr<Space>& space : m_spaces)
            if (is_it(*space))
                return *space;
        return *m_spaces.emplace_back(make());
    }

    // The level is another one there.
    template <typename Box>
    void changed(const Box& box)
    {
        for (const std::unique_ptr<Space>& space : m_spaces)
            space->changed(box);
    }

    // The frame's end, when nobody searches: what was asked for goes to the lane, no more than `most` tiles of it. `begin` is
    // told the space and the tile and gives who makes that tile, on the lane, out of the faces in its box.
    template <typename Begin>
    void update(const u32 most, const Begin& begin)
    {
        u32 left = most;
        for (const std::unique_ptr<Space>& space : m_spaces)
        {
            space->take_wanted(m_wanted, left);
            left -= u32(m_wanted.size());
            for (const u32 tile : m_wanted)
                Assets::lane().add(std::make_unique<Work<decltype(begin(*space, tile))>>(*space, tile, m_water, begin(*space, tile)),
                    {.priority = Assets::Priority::Announced, .owner = this});
        }
    }

    // `say` is told every space before it goes.
    template <typename Say>
    void unload(const Say& say)
    {
        if (m_spaces.empty())
            return;
        Assets::lane().drop_of(this);
        {
            // What a loader holds reads the level and its space.
            const Assets::Lane::Pause idle(Assets::lane());
        }
        for (const std::unique_ptr<Space>& space : m_spaces)
            say(*space);
        m_spaces.clear();
    }

private:
    template <typename Make>
    class Work final : public Assets::Work
    {
        Space& m_space;
        const CDB::MODEL& m_level;
        const u32 m_tile;
        const LevelFaces::Water m_water;
        const Make m_make;
        std::invoke_result_t<const Make&, const LevelFaces::Faces&> m_made;

    public:
        Work(Space& space, const u32 tile, const LevelFaces::Water water, Make make)
            : m_space(space), m_level(*Level().ObjectSpace.GetStaticModel()), m_tile(tile), m_water(water), m_make(std::move(make))
        {
        }

        void load() override
        {
            LevelFaces::Faces faces;
            LevelFaces::in(m_level, m_space.box_of(m_tile), m_water, faces);
            m_made = m_make(faces);
        }

        bool finish() override
        {
            m_space.adopt(m_tile, std::move(m_made));
            return true;
        }
    };

    const LevelFaces::Water m_water;
    xr_vector<std::unique_ptr<Space>> m_spaces;
    xr_vector<u32> m_wanted;
};
