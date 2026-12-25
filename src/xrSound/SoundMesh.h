// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The triangles a sound meets: the walls of a level, the sheets that muffle and the bounds of the zones. The sound asks
// them by rays; the collision stands above it, has the triangles and defines these (src/xrCDB/SoundMesh.cpp).
#pragma once

#include "Common/world/Triangles.h"

#include <memory>
#include <span>

namespace CDB
{
class MODEL;
}

namespace sound_mesh
{
struct Release
{
    void operator()(CDB::MODEL* mesh) const;
};
using Owned = std::unique_ptr<CDB::MODEL, Release>;

// A triangle by itself: the corners that lie within a centimetre of one another become one.
struct Sheet
{
    Fvector corners[3];
    u32 mark; // CDB::TRI::dummy
};

[[nodiscard]] Owned build(const Fvector* corners, u32 corners_count, const CDB::TRI* faces, u32 faces_count);
[[nodiscard]] Owned build(std::span<const Sheet> sheets);

[[nodiscard]] std::span<const CDB::TRI> faces(const CDB::MODEL& mesh);
[[nodiscard]] const Fvector* corners(const CDB::MODEL& mesh);
[[nodiscard]] bool has_terrain(const CDB::MODEL& mesh);
// Another number after every change of the terrain.
[[nodiscard]] u32 terrain_serial(const CDB::MODEL& mesh);

// Every triangle the ray meets, in no order; `cull` leaves out those it meets from behind. From any thread, as below.
void visit(const CDB::MODEL& mesh, bool cull, const Fvector& from, const Fvector& way, float length,
    CDB::ray_visitor* visitor, void* context);
// The nearest of those the filter takes, or of all without one.
[[nodiscard]] bool nearest(const CDB::MODEL& mesh, const Fvector& from, const Fvector& way, float length,
    CDB::ray_filter* takes, const void* context, CDB::RAY_HIT& hit);
} // namespace sound_mesh
