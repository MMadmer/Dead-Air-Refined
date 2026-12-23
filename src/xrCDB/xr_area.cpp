#include "stdafx.h"

#include "xr_area.h"
#include "xrEngine/xr_object.h"
#include "Common/LevelStructure.hpp"
#include "xrEngine/xr_collide_form.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_level_edits.h"

//----------------------------------------------------------------------
// Class	: CObjectSpaceData
// Purpose	: stores thread sensitive data
//----------------------------------------------------------------------
thread_local xrXRC CObjectSpaceData::xrc("object space");
thread_local collide::rq_results CObjectSpaceData::r_temp;
thread_local xr_vector<ISpatial*> CObjectSpaceData::r_spatial;

using namespace collide;

//----------------------------------------------------------------------
// Class	: CObjectSpace
// Purpose	: stores space slots
//----------------------------------------------------------------------
CObjectSpace::CObjectSpace(ISpatial_DB* spatialSpace)
    : SpatialSpace(spatialSpace)
{
#ifdef DEBUG
    if (GEnv.RenderFactory)
        m_pRender = xr_new<FactoryPtr<IObjectSpaceRender>>();
#endif
    m_BoundingVolume.invalidate();
}
//----------------------------------------------------------------------
CObjectSpace::~CObjectSpace()
{
#ifdef DEBUG
    xr_delete(m_pRender);
#endif
}
//----------------------------------------------------------------------

//----------------------------------------------------------------------
int CObjectSpace::GetNearest(xr_vector<ISpatial*>& q_spatial, xr_vector<IGameObject*>& q_nearest, const Fvector& point,
    float range, IGameObject* ignore_object)
{
    q_spatial.clear();
    // Query objects
    q_nearest.clear();
    Fsphere Q;
    Q.set(point, range);
    Fvector B;
    B.set(range, range, range);
    SpatialSpace->q_box(q_spatial, 0, STYPE_COLLIDEABLE, point, B);

    // Iterate
    for (auto& it : q_spatial)
    {
        IGameObject* O = it->dcast_GameObject();
        if (!O)
            continue;
        if (O == ignore_object)
            continue;
        Fsphere mS = {O->GetSpatialData().sphere.P, O->GetSpatialData().sphere.R};
        if (Q.intersect(mS))
            q_nearest.push_back(O);
    }

    return q_nearest.size();
}

//----------------------------------------------------------------------
int CObjectSpace::GetNearest(
    xr_vector<IGameObject*>& q_nearest, const Fvector& point, float range, IGameObject* ignore_object)
{
    return (GetNearest(r_spatial, q_nearest, point, range, ignore_object));
}

//----------------------------------------------------------------------
int CObjectSpace::GetNearest(xr_vector<IGameObject*>& q_nearest, ICollisionForm* obj, float range)
{
    IGameObject* O = obj->Owner();
    return GetNearest(q_nearest, O->GetSpatialData().sphere.P, range + O->GetSpatialData().sphere.R, O);
}

//----------------------------------------------------------------------

// ---- XMS collision overlays (.xcform) ---------------------------------------
// Module-supplied world-space triangle soups merged into the static model
// BEFORE the tree is built: base triangles keep their indices, overlay
// triangles append at the end, so rq_result.element semantics never change.
namespace
{
#pragma pack(push, 1)
struct XcformTri
{
    u32 v0, v1, v2;
    u16 material_index;
    u16 pad;
};
#pragma pack(pop)

struct XcformMerge
{
    xr_vector<Fvector> verts;
    xr_vector<CDB::TRI> tris;
    // Cut regions drop BASE triangles that fall entirely inside them, which is
    // what makes a hole possible at all - appending alone can only add matter.
    // Vertices are never removed: overlay triangles index the base vertex array
    // by offset, and compacting it would mean remapping every consumer of
    // CDB::TRI::verts.
    xr_vector<Fbox> cuts;
};

bool xms_load_xcform_overlays(pcstr level_name, u32 base_verts, XcformMerge& out)
{
    if (!XMS::Active())
        return false;

    u32 vertex_cursor = base_verts;
    for (const XMS::Module& m : XMS::Modules())
    {
        if (!XMS::ModuleApplies(m))
            continue;
        string_path path;
        xr_sprintf(path, "%slevels" DELIMITER "%s" DELIMITER "overlay.xcform", m.root.c_str(), level_name);
        FILE* f = fopen(path, "rb");
        if (!f)
            continue;
        fseek(f, 0, SEEK_END);
        const long len = ftell(f);
        fseek(f, 0, SEEK_SET);
        xr_vector<u8> raw(size_t(std::max(0l, len)));
        const size_t got = len > 0 ? fread(raw.data(), 1, size_t(len), f) : 0;
        fclose(f);
        raw.resize(got);
        if (raw.size() < 16)
            continue;

        const u8* cursor = raw.data();
        const u8* end = raw.data() + raw.size();
        const auto read_u32 = [&]() { u32 v; memcpy(&v, cursor, 4); cursor += 4; return v; };
        const auto read_u16 = [&]() { u16 v; memcpy(&v, cursor, 2); cursor += 2; return v; };
        if (read_u32() != 0x31464358 /*XCF1*/)
        {
            Msg("! XMS: bad xcform header [%s]", path);
            continue;
        }
        const u32 xcform_version = read_u32();
        if (xcform_version != 1 && xcform_version != 2)
        {
            Msg("! XMS: unsupported xcform version %u [%s]", xcform_version, path);
            continue;
        }
        const u16 sector = read_u16();
        read_u16(); // reserved
        const u32 material_count = read_u32();
        const u16 default_material = XMS::ResolveMaterial("default");
        if (default_material == u16(-1))
        {
            // no resolver registered - ids would blow up the remap pass
            Msg("! XMS: material resolver missing, xcform overlay skipped [%s]", path);
            continue;
        }
        xr_vector<u16> materials;
        materials.reserve(material_count);
        for (u32 i = 0; i < material_count && cursor < end; ++i)
        {
            pcstr name = (pcstr)cursor;
            cursor += xr_strlen(name) + 1;
            const u16 game_id = XMS::ResolveMaterial(name);
            if (game_id == u16(-1))
                Msg("! XMS: unknown game material [%s] in %s, using default", name, path);
            materials.push_back(game_id == u16(-1) ? default_material : game_id);
        }
        if (cursor + 4 > end)
            continue;
        const u32 vertex_count = read_u32();
        if (cursor + size_t(vertex_count) * sizeof(Fvector) + 4 > end)
        {
            Msg("! XMS: truncated xcform [%s]", path);
            continue;
        }
        const Fvector* file_verts = (const Fvector*)cursor;
        cursor += size_t(vertex_count) * sizeof(Fvector);
        const u32 tri_count = read_u32();
        if (cursor + size_t(tri_count) * sizeof(XcformTri) > end)
        {
            Msg("! XMS: truncated xcform tris [%s]", path);
            continue;
        }
        const XcformTri* file_tris = (const XcformTri*)cursor;

        out.verts.insert(out.verts.end(), file_verts, file_verts + vertex_count);
        for (u32 i = 0; i < tri_count; ++i)
        {
            const XcformTri& src = file_tris[i];
            if (src.v0 >= vertex_count || src.v1 >= vertex_count || src.v2 >= vertex_count)
                continue;
            CDB::TRI tri{};
            tri.verts[0] = vertex_cursor + src.v0;
            tri.verts[1] = vertex_cursor + src.v1;
            tri.verts[2] = vertex_cursor + src.v2;
            // material here is the persistent game-mtl ID; the game's
            // build_callback remaps it to a runtime index like base tris
            tri.material =
                (src.material_index < materials.size() ? materials[src.material_index] : default_material) & 0x3FFF;
            tri.sector = sector;
            out.tris.emplace_back(tri);
        }
        cursor += size_t(tri_count) * sizeof(XcformTri);

        u32 cut_count = 0;
        if (xcform_version >= 2 && cursor + 4 <= end)
        {
            cut_count = read_u32();
            const auto read_float = [&]() { float v; memcpy(&v, cursor, 4); cursor += 4; return v; };
            for (u32 i = 0; i < cut_count && cursor + 24 <= end; ++i)
            {
                Fvector centre, extent;
                centre.x = read_float(); centre.y = read_float(); centre.z = read_float();
                extent.x = read_float(); extent.y = read_float(); extent.z = read_float();
                out.cuts.emplace_back().setb(centre, extent); // setb takes half-extents
            }
        }

        vertex_cursor = base_verts + u32(out.verts.size());
        Msg("* XMS: collision overlay [%s]: %u verts, %u tris, %u cut(s) (module %s)", level_name, vertex_count,
            tri_count, cut_count, m.id.c_str());
    }
    return !out.tris.empty() || !out.cuts.empty();
}

// overlay.cut: every region, in order, clips the base triangles `tris` (and what an earlier
// region left of them). A triangle that is cut is replaced in place by the parts that stay; their
// new vertices go to the end of the vertex array, after the overlays', whose triangles index it
// by offset. Returns how many triangles were cut.
u32 xms_apply_level_cuts(const XMS::LevelCuts& cuts, xr_vector<Fvector>& verts, xr_vector<CDB::TRI>& tris)
{
    u32 cut = 0;
    xr_vector<CDB::TRI> base, next;
    base.swap(tris);
    for (const XMS::CutRegion& region : cuts.regions)
    {
        const XMS::Cut::Region view = region.view();
        // The rectangle's box in the world, a centimetre wider: a triangle beyond it cannot be cut.
        const float cs = _abs(_cos(region.yaw)), sn = _abs(_sin(region.yaw));
        const float ex = cs * region.half.x + sn * region.half.z + 0.01f;
        const float ez = sn * region.half.x + cs * region.half.z + 0.01f;
        next.clear();
        next.reserve(base.size());
        for (const CDB::TRI& tri : base)
        {
            const Fvector corners[3] = {verts[tri.verts[0]], verts[tri.verts[1]], verts[tri.verts[2]]};
            const float min_x = std::min({corners[0].x, corners[1].x, corners[2].x});
            const float max_x = std::max({corners[0].x, corners[1].x, corners[2].x});
            const float min_z = std::min({corners[0].z, corners[1].z, corners[2].z});
            const float max_z = std::max({corners[0].z, corners[1].z, corners[2].z});
            XMS::Cut::Result result;
            if (max_x < region.centre.x - ex || min_x > region.centre.x + ex || max_z < region.centre.z - ez ||
                min_z > region.centre.z + ez ||
                !XMS::Cut::ClipTriangle(view, &corners[0].x, &corners[1].x, &corners[2].x, result))
            {
                next.push_back(tri);
                continue;
            }
            ++cut;
            u32 ids[XMS::Cut::max_points];
            for (int p = 0; p < result.points; ++p)
            {
                const float* w = result.weights[p];
                const int vertex = w[0] == 1.f ? 0 : w[1] == 1.f ? 1 : w[2] == 1.f ? 2 : -1;
                if (vertex >= 0)
                {
                    ids[p] = tri.verts[vertex];
                    continue;
                }
                Fvector v;
                v.set(corners[0].x * w[0] + corners[1].x * w[1] + corners[2].x * w[2],
                    corners[0].y * w[0] + corners[1].y * w[1] + corners[2].y * w[2],
                    corners[0].z * w[0] + corners[1].z * w[1] + corners[2].z * w[2]);
                ids[p] = u32(verts.size());
                verts.push_back(v);
            }
            for (int t = 0; t < result.triangles; ++t)
            {
                CDB::TRI part = tri;
                for (int k = 0; k < 3; ++k)
                    part.verts[k] = ids[result.indices[t][k]];
                next.push_back(part);
            }
        }
        base.swap(next);
    }
    tris.swap(base);
    return cut;
}
} // namespace

void CObjectSpace::Load(CDB::build_callback* by_number, CDB::remapping_materials_callback* by_name)
{
    IReader* F = FS.r_open("$level$", "level.cform");
    R_ASSERT(F);

    hdrCFORM H;
    F->r(&H, sizeof(hdrCFORM));
    R_ASSERT(CFORM_CURRENT_VERSION == H.version);

    const Fvector* verts = (const Fvector*)F->pointer();
    const CDB::TRI* tris = (const CDB::TRI*)(verts + H.vertcount);

    // A file with a tree of its own numbers its materials by the list in front of that; the tree is made here.
    xr_map<u16, shared_str> materials;
    bool named = false;
    F->advance(size_t(H.vertcount) * sizeof(Fvector) + size_t(H.facecount) * sizeof(CDB::TRI));
    if (F->elapsed() > sizeof(u32) && F->r_u32() == CFORM_CACHE_CURRENT_VERSION)
    {
        named = true;
        for (u32 left = F->r_u32(); left; --left)
        {
            const u16 number = F->r_u16();
            F->r_stringZ(materials[number]);
        }
    }

    // XMS: merge module collision overlays
    XcformMerge merge;
    XMS::LevelCuts level_cuts;
    xr_vector<Fvector> merged_verts;
    xr_vector<CDB::TRI> merged_tris;
    // "$level$" m_Add carries a trailing delimiter - strip it for the level's name
    string_path level_name{};
    if (FS.path_exist("$level$"))
    {
        xr_strcpy(level_name, FS.get_path("$level$")->m_Add);
        if (const size_t len = xr_strlen(level_name); len && level_name[len - 1] == _DELIMITER)
            level_name[len - 1] = 0;
    }
    const bool overlays = level_name[0] && xms_load_xcform_overlays(level_name, H.vertcount, merge);
    if (level_name[0])
        XMS::ReadLevelCuts(level_name, level_cuts);
    if (overlays || !level_cuts.regions.empty())
    {
        merged_verts.reserve(size_t(H.vertcount) + merge.verts.size());
        merged_verts.assign(verts, verts + H.vertcount);
        merged_verts.insert(merged_verts.end(), merge.verts.begin(), merge.verts.end());

        merged_tris.reserve(size_t(H.facecount) + merge.tris.size());
        if (merge.cuts.empty())
            merged_tris.assign(tris, tris + H.facecount);
        else
        {
            // A base triangle goes only when it lies wholly inside a cut - a
            // partial test would eat the whole terrain sheet for a small box.
            // Base indices below the first survivor stay put; the ones after it
            // shift, which is safe because no triangle index outlives a level load.
            u32 dropped = 0;
            for (u32 i = 0; i < H.facecount; ++i)
            {
                const CDB::TRI& tri = tris[i];
                bool cut = false;
                for (const Fbox& region : merge.cuts)
                {
                    if (!region.contains(verts[tri.verts[0]]) || !region.contains(verts[tri.verts[1]]) ||
                        !region.contains(verts[tri.verts[2]]))
                        continue;
                    cut = true;
                    break;
                }
                if (cut)
                    ++dropped;
                else
                    merged_tris.push_back(tri);
            }
            Msg("* XMS: collision cuts removed %u base triangle(s) of %u", dropped, H.facecount);
        }
        if (!level_cuts.regions.empty())
            XMS::NoteCollisionCuts(level_name, xms_apply_level_cuts(level_cuts, merged_verts, merged_tris));
        merged_tris.insert(merged_tris.end(), merge.tris.begin(), merge.tris.end());
        for (const Fvector& v : merge.verts)
            H.aabb.modify(v);
        H.vertcount = u32(merged_verts.size());
        H.facecount = u32(merged_tris.size());
        verts = merged_verts.data();
        tris = merged_tris.data();
    }

    // (The overlays' triangles, at the end, have the game's own numbers whatever the file has.)
    struct Context
    {
        CDB::build_callback* by_number;
        CDB::remapping_materials_callback* by_name;
        xr_map<u16, shared_str>* materials;
        u32 named;
    } context{by_number, by_name, &materials, named ? H.facecount - u32(merge.tris.size()) : 0};
    Static.build(verts, H.vertcount, tris, H.facecount,
        [](Fvector* V, u32 Vcnt, CDB::TRI* T, u32 count, void* ctx) {
            const Context& c = *static_cast<Context*>(ctx);
            if (c.named)
                c.by_name(T, c.named, *c.materials);
            c.by_number(V, Vcnt, T + c.named, count - c.named, nullptr);
        },
        &context);
    // (No triangles: the level's ground is its voxel terrain, whose box the bounds take in.)
    if (H.facecount)
        m_BoundingVolume.set(H.aabb);
    else
        m_BoundingVolume.invalidate();
    FS.r_close(F);
}

void CObjectSpace::AttachTerrain(vox_collider* collider, const Fbox& box)
{
    Static.attach_terrain(collider);
    if (!collider)
        return;
    m_BoundingVolume.modify(box.vMin);
    m_BoundingVolume.modify(box.vMax);
}

void CObjectSpace::Edit(
    const xr_vector<u32>& removed, const xr_vector<Fvector>& add_verts, const xr_vector<CDB::TRI>& add_tris)
{
    const u32 nv = Static.get_verts_count(), nt = Static.get_tris_count();
    const u32 verts_count = nv + u32(add_verts.size()), tris_count = nt - u32(removed.size()) + u32(add_tris.size());
    Fvector* const verts = xr_alloc<Fvector>(verts_count);
    std::copy(add_verts.begin(), add_verts.end(), std::copy_n(Static.get_verts(), nv, verts));
    CDB::TRI* const tris = xr_alloc<CDB::TRI>(tris_count);
    CDB::TRI* to = tris;
    u32 from = 0;
    for (const u32 gone : removed)
    {
        to = std::copy_n(Static.get_tris() + from, gone - from, to);
        from = gone + 1;
    }
    to = std::copy_n(Static.get_tris() + from, nt - from, to);
    for (CDB::TRI t : add_tris)
    {
        for (u32& v : t.verts)
            v += nv;
        *to++ = t;
    }
    for (const Fvector& v : add_verts)
        m_BoundingVolume.modify(v);

    // (The model is made anew: the terrain beside it comes back once it is.)
    vox_collider* const terrain = Static.get_terrain();
    Static.clear();
    Static.adopt(verts, verts_count, tris, tris_count);
    Static.attach_terrain(terrain);
}

//----------------------------------------------------------------------
#ifdef DEBUG
void CObjectSpace::dbgRender() { (*m_pRender)->dbgRender(); }
#endif
// XXX stats: add to statistics
void CObjectSpace::DumpStatistics(IGameFont& font, IPerformanceAlert* alert) { xrc.DumpStatistics(font, alert); }
