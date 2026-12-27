// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which liquid faces are water (env/DrawnWater.h): those a drawn surface lies over.
#include "xrEngine/stdafx.h"

#include "xrEngine/env/DrawnWater.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "check.h"

#include <vector>

namespace
{
enum Material : u32
{
    ground,
    water,
};

class Level
{
    std::vector<Fvector> m_verts;
    std::vector<CDB::TRI> m_tris;

public:
    // The number of the triangle.
    u32 face(const Fvector& a, const Fvector& b, const Fvector& c, u32 material)
    {
        CDB::TRI tri{};
        for (u32 i = 0; i < 3; ++i)
            tri.verts[i] = u32(m_verts.size()) + i;
        tri.face.material = material;
        m_verts.insert(m_verts.end(), {a, b, c});
        m_tris.push_back(tri);
        return u32(m_tris.size()) - 1;
    }
    u32 flat(float x, float z, float size, float y, u32 material)
    {
        return face({x, y, z}, {x, y, z + size}, {x + size, y, z}, material);
    }
    xr_vector<u8> water_under(const xr_vector<Fbox>& drawn) const
    {
        CDB::MODEL model;
        model.build(m_verts.data(), u32(m_verts.size()), m_tris.data(), u32(m_tris.size()));
        return env::drawn_water(model, {0, SGameMtl::flPassable | SGameMtl::flLiquid}, drawn);
    }
};

Fbox surface(float x0, float z0, float x1, float z1, float y) { return Fbox().set(x0, y, z0, x1, y, z1); }
} // namespace

TEST(drawn_water, a_pond_and_not_the_window_frames_over_it)
{
    Level level;
    const u32 pond = level.flat(0.f, 0.f, 8.f, 0.f, water);
    const u32 frame = level.flat(2.f, 2.f, .07f, 3.62f, water);
    const u32 cellar = level.flat(40.f, 0.f, 4.f, 0.f, water);
    const u32 shore = level.flat(0.f, 0.f, 8.f, 0.f, ground);
    const xr_vector<u8> is_water = level.water_under({surface(-1.f, -1.f, 9.f, 9.f, 0.f)});
    CHECK(is_water[pond]);
    CHECK(!is_water[frame], "nothing draws water at its height");
    CHECK(!is_water[cellar], "nothing draws water in the cellar");
    CHECK(!is_water[shore]);
}

TEST(drawn_water, a_wall_under_a_drawn_fall_is_no_surface)
{
    Level level;
    const u32 fall = level.face({0.f, 0.f, 0.f}, {0.f, 4.f, .3f}, {2.f, 0.f, 0.f}, water);
    const u32 stream = level.face({0.f, 4.f, 0.f}, {0.f, 3.f, 4.f}, {2.f, 4.f, 0.f}, water);
    const xr_vector<u8> is_water = level.water_under({Fbox().set(0.f, 0.f, 0.f, 2.f, 4.f, 4.f)});
    CHECK(!is_water[fall]);
    CHECK(is_water[stream]);
}

TEST(drawn_water, a_level_that_draws_none_has_none)
{
    Level level;
    const u32 puddle = level.flat(0.f, 0.f, 8.f, 0.f, water);
    level.flat(0.f, 0.f, 8.f, -1.f, ground);
    const xr_vector<u8> is_water = level.water_under({});
    CHECK(is_water.size() == 2);
    CHECK(!is_water[puddle]);
}
