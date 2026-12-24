#include "stdafx.h"

#include "xrCDB.h"

using namespace CDB;

void MODEL::clear()
{
    attach_terrain(nullptr);
    tree.clear();
    xr_free(tris);
    tris_count = 0;
    xr_free(verts);
    verts_count = 0;
}

void MODEL::attach_terrain(vox_collider* collider)
{
    if (collider == terrain)
        return;
    // (The arrays of a collider are its own: a model that leaves one takes copies along.)
    const bool room = !collider || vox_collider_room(collider, tris_count, verts_count);
    R_ASSERT2(room, "The collision of the level has no room beside the voxel terrain's.");
    TRI* const new_tris = collider ? reinterpret_cast<TRI*>(vox_collider_triangles(collider)) : xr_alloc<TRI>(tris_count);
    Fvector* const new_verts =
        collider ? reinterpret_cast<Fvector*>(vox_collider_vertices(collider)) : xr_alloc<Fvector>(verts_count);
    if (tris_count)
        std::memcpy(new_tris, tris, size_t(tris_count) * sizeof(TRI));
    if (verts_count)
        std::memcpy(new_verts, verts, size_t(verts_count) * sizeof(Fvector));
    if (!terrain)
    {
        xr_free(tris);
        xr_free(verts);
    }
    tris = new_tris;
    verts = new_verts;
    terrain = collider;
}

u32 MODEL::terrain_serial() const { return terrain ? vox_collider_serial(terrain) : 0; }

void MODEL::build(const Fvector* V, u32 Vcnt, const TRI* T, u32 Tcnt, build_callback* bc, void* bcp)
{
    // (None at all: a level whose ground is a voxel terrain and that has no static geometry.)
    if (!Tcnt)
        return;
    Fvector* const new_verts = xr_alloc<Fvector>(Vcnt);
    std::memcpy(new_verts, V, size_t(Vcnt) * sizeof(Fvector));
    TRI* const new_tris = xr_alloc<TRI>(Tcnt);
    std::memcpy(new_tris, T, size_t(Tcnt) * sizeof(TRI));
    if (bc)
        bc(new_verts, Vcnt, new_tris, Tcnt, bcp);
    adopt(new_verts, Vcnt, new_tris, Tcnt);
}

void MODEL::adopt(Fvector* V, u32 Vcnt, TRI* T, u32 Tcnt)
{
    R_ASSERT(!tris_count && !terrain && Vcnt >= 4 && Tcnt >= 2);
    verts = V;
    verts_count = Vcnt;
    tris = T;
    tris_count = Tcnt;
    tree.build(verts, tris, tris_count);
}

size_t MODEL::memory() const
{
    return sizeof(*this) + tree.memory() + size_t(verts_count) * sizeof(Fvector) + size_t(tris_count) * sizeof(TRI);
}

COLLIDER::~COLLIDER() { r_free(); }
RESULT& COLLIDER::r_add() { return rd.emplace_back(RESULT()); }
void COLLIDER::r_free() { rd.clear(); }
