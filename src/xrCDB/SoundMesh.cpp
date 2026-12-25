// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCDB.h"
#include "xrSound/SoundMesh.h"

namespace sound_mesh
{
void Release::operator()(CDB::MODEL* mesh) const { xr_delete(mesh); }

Owned build(const Fvector* corners, u32 corners_count, const CDB::TRI* faces, u32 faces_count)
{
    Owned mesh(xr_new<CDB::MODEL>());
    mesh->build(corners, corners_count, faces, faces_count);
    return mesh;
}

Owned build(std::span<const Sheet> sheets)
{
    CDB::Collector welded;
    for (const Sheet& sheet : sheets)
        welded.add_face_packed_D(sheet.corners[0], sheet.corners[1], sheet.corners[2], sheet.mark, .01f);
    return build(welded.getV(), u32(welded.getVS()), welded.getT(), u32(welded.getTS()));
}

std::span<const CDB::TRI> faces(const CDB::MODEL& mesh) { return {mesh.get_tris(), size_t(mesh.get_tris_count())}; }
const Fvector* corners(const CDB::MODEL& mesh) { return mesh.get_verts(); }
bool has_terrain(const CDB::MODEL& mesh) { return mesh.get_terrain(); }
u32 terrain_serial(const CDB::MODEL& mesh) { return mesh.terrain_serial(); }

void visit(const CDB::MODEL& mesh, bool cull, const Fvector& from, const Fvector& way, float length,
    CDB::ray_visitor* visitor, void* context)
{
    CDB::ray_visit(cull ? CDB::OPT_CULL : 0, mesh, from, way, length, visitor, context);
}

bool nearest(const CDB::MODEL& mesh, const Fvector& from, const Fvector& way, float length, CDB::ray_filter* takes,
    const void* context, CDB::RAY_HIT& hit)
{
    return CDB::ray_nearest(0, mesh, from, way, length, takes, context, hit);
}
} // namespace sound_mesh
