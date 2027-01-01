// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's collision mesh on the GPU and the near ground window (docs/dead-air/SNOW.md, da_ground.h).
//
// Upload, once per level: every CDB triangle as (i0, i1, i2, flags) and every vertex, for the grass and
// for the window below, plus a CPU index of the triangles that can carry snow by 16 m cells.
// Window: N x N texels around the camera, toroidal (a texel is the world texel modulo N), moved in steps
// of 16 texels. A strip the camera moves into is cleared, rasterised from the triangles of its cells
// (da_ground_raster.cs: conservative, the topmost surface wins; the lowest floor besides) and resolved
// together with an apron (da_ground_resolve.cs): Htop, the base the ground's snow lies on (the opened Hg, or
// the ground a roof, a wall or a vehicle stands on, where the bake knows of such a cover), the shelter it gives,
// the cliff taper of the snow grid and the continuous quantities of the waterline (the bed under the water, the
// level of the water within reach). Water is what is drawn as water (env/DrawnWater.h): the other liquid faces
// are not rasterised.
// Snow shells, once per bake: the snow lying on everything standing over the terrain - roofs, decks,
// vehicles, crates, slabs, fence tops - as real geometry built from the collision's faces that look up
// (da_snow_shell.vs raises them by the roof's snow, rounded off toward their open edges), so a roof's snow
// follows its own edges at every distance instead of a height field's cells.

#include "stdafx.h"
#include "da_ground.h"
#include "da_snow.h"
#include "da_snow_gpu.h"
#include "da_voxel.h"

#include "xrMaterialSystem/GameMtlLib.h"
#include "xrEngine/da_snow_field.h"
#include "xrEngine/da_snow_materials.h"
#include "xrEngine/env/DrawnWater.h"
#include "xrCDB/Frustum.h"

#include <execution>
#include <numeric>
#include <shared_mutex>

namespace xray::render
{
namespace
{
using namespace da_snow_gpu;

constexpr u32 k_flag_passable = 1u << 16;
constexpr u32 k_flag_water = 1u << 17;
constexpr u32 k_flag_road = 1u << 18;
constexpr float k_cell = 16.f; // metres per cell of the triangle index
constexpr int k_step = 16;     // window texels per move
constexpr int k_chunk = 32;    // texels per side of a raster work item (da_ground_raster.cs)
constexpr int k_apron = 8;     // texels a raster change reaches through the resolve (DA_GR_AP, da_ground_resolve.cs)
constexpr int k_edge = 8;      // texels at the window's edge whose neighbourhood is cut off
constexpr float k_rail_cell = 4.f;

// configs\engine\snow_ground.ltx.
constexpr u32 k_presets = 5;
struct SnowGround
{
    std::array<u32, k_presets> side;
    std::array<float, k_presets> texel;
    float blend;

    void Read(const Tuning::Section& in)
    {
        in(side, "side", 64, 4096);
        for (u32& n : side)
            n -= n % u32(k_step);
        in(texel, "texel", 0.01f, 16.f);
        in(blend, "blend", 0.01f);
    }
};
const Tuning::Table<SnowGround> g_snow_ground{"engine_snow_ground"};

struct SnowRoofs
{
    float edge_step, edge_reach, steepest, over_ground, corner_over_ground, cover_height, cover_from, snow_height;
    int edge_segments;
    u32 vertices;
    float least_area, least_width, crease_cosine, most_creases;

    void Read(const Tuning::Section& in)
    {
        in(edge_step, "edge_step", 0.01f);
        // (A step along an edge takes eight bits of a vertex's key.)
        in(edge_segments, "edge_segments", 1, 254);
        in(edge_reach, "edge_reach", 0.f, 8.f);
        in(steepest, "steepest", 0.f, 1.f);
        in(over_ground, "over_ground");
        in(corner_over_ground, "corner_over_ground");
        in(cover_height, "cover_height");
        in(cover_from, "cover_from");
        in(vertices, "vertices", 0, 64);
        in(snow_height, "snow_height");
        in(least_area, "least_area");
        in(least_width, "least_width");
        in(crease_cosine, "crease_cosine");
        in(most_creases, "most_creases");
    }
};
const Tuning::Table<SnowRoofs> g_snow_roofs{"engine_snow_roofs"};

constexpr pcstr k_name_raw_solid = "$user$da_ground_raw_solid";
constexpr pcstr k_name_raw_water = "$user$da_ground_raw_water";
constexpr pcstr k_name_raw_low = "$user$da_ground_raw_low";
constexpr pcstr k_name_terrain = "$user$da_snow_ground"; // da_snow.cpp
constexpr pcstr k_name_walk = "$user$da_snow_walk";      // da_snow.cpp
constexpr pcstr k_name_overhang = "$user$da_snow_overhang"; // da_snow.cpp
constexpr pcstr k_name_top = "$user$da_ground_top";
constexpr pcstr k_name_base = "$user$da_ground_base";
constexpr pcstr k_name_shore = "$user$da_ground_shore";

struct Ground
{
    // The collision mesh: GPU copies, and the level's own arrays the index points into.
    gvk::Buffer* verts = nullptr;
    gvk::ShaderResourceView* verts_srv = nullptr;
    gvk::Buffer* tris = nullptr;
    gvk::ShaderResourceView* tris_srv = nullptr;
    u32 tri_count = 0;
    Fbox bounds{};
    const Fvector* cpu_verts = nullptr;
    const CDB::TRI* cpu_tris = nullptr;
    xr_vector<u32> tri_flags; // the flags word of each row (material, passable, water, road)
    // Triangles that can carry snow by 16 m cells (a triangle is listed in every cell it overlaps).
    u32 cells_x = 0, cells_z = 0;
    xr_vector<u32> cell_first;
    xr_vector<u32> cell_tris;
    xr_vector<u32> tri_mark;
    u32 mark = 0;

    // Raster work items of one strip: (triangle, chunk origin in the strip).
    Buffer work;
    xr_vector<u32> work_cpu;

    u32 preset = 4;
    u32 n = 0;
    float texel = 0.f;
    Texture raw_solid, raw_water, raw_low, top, base, shore;
    u32 terrain_version = 0; // da_snow_level_terrain's upload the window was built with
    int org_x = 0, org_z = 0;
    bool valid = false;

    // The voxel terrain (da_voxel.cpp): its maps of the frame, the change of it the window holds.
    DaVoxelMaps voxel;
    u32 voxel_serial = 0;

    Compute clear, raster, resolve, terrain;
    bool shaders_tried = false;
    bool shaders_ok = false;

    // snow shells: chunks of up to 65536 vertices (16-bit indices from each chunk's first vertex)
    struct ShellChunk
    {
        Fbox box;
        u32 base_vertex, vcount, first_index, tris;
    };
    gvk::Buffer* shell_vb = nullptr;
    gvk::Buffer* shell_ib = nullptr;
    // The level's collision model the shells cast their cover rays into.
    CDB::MODEL* model = nullptr;
    ref_geom shell_geom;
    xr_vector<ShellChunk> shell_chunks;
};
Ground g;
// The collision mesh's arrays against a level change while the snow's builder reads them (da_ground_shells_prepare).
std::shared_mutex g_cpu_readers;

pcstr short_name(pcstr name)
{
    pcstr slash = strrchr(name, '\\');
    pcstr fwd = strrchr(name, '/');
    if (fwd && (!slash || fwd > slash))
        slash = fwd;
    return slash ? slash + 1 : name;
}

// The lists hold GMLib names with or without the "materials\\" folder; both sides compare short.
bool in_list(const xr_string& list, pcstr name)
{
    const int count = _GetItemCount(list.c_str());
    string128 item;
    for (int i = 0; i < count; ++i)
    {
        if (!xr_stricmp(short_name(_GetItem(list.c_str(), i, item)), name))
            return true;
    }
    return false;
}

// [snow_bake] of dead_air_x64_seasons.ltx: material lists by GMLib name (docs/dead-air/SEASON_DATA.md).
SDaSnowMaterials read_lists()
{
    SDaSnowMaterials lists = *g_da_snow_materials;
    if (!FS.exist("$game_config$", "dead_air_x64_seasons.ltx"))
        return lists;
    string_path fn;
    FS.update_path(fn, "$game_config$", "dead_air_x64_seasons.ltx");
    CInifile ini(fn, TRUE);
    constexpr pcstr sect = "snow_bake";
    if (!ini.section_exist(sect))
        return lists;
    const auto read = [&](pcstr key, xr_string& out) {
        if (ini.line_exist(sect, key))
            out = ini.r_string(sect, key);
    };
    read("road", lists.road);
    read("skip", lists.skip);
    read("rail", lists.rail);
    read("rail_ballast", lists.ballast);
    read("trunk", lists.trunk);
    if (ini.line_exist(sect, "rail_dilation"))
        lists.rail_dilation = std::max(ini.r_float(sect, "rail_dilation"), 0.f);
    return lists;
}

Fvector centroid(const CDB::TRI& t, const Fvector* v)
{
    Fvector c;
    c.add(v[t.verts[0]], v[t.verts[1]]).add(v[t.verts[2]]).div(3.f);
    return c;
}

// The rows of the triangle buffer: indices and flags (da_ground.h). Railway ballast is gravel too: a
// gravel triangle within the dilation of a rail (a rail material lying just above gravel) is no road.
void build_rows(const CDB::MODEL& model, const Fbox& bounds, const xr_vector<u8>& drawn_water, xr_vector<u32>& rows)
{
    const SDaSnowMaterials lists = read_lists();
    const u32 materials = u32(GMLib.CountMaterial());
    xr_vector<u32> mflags(materials, 0);
    xr_vector<u8> mkind(materials, 0); // 1 rail, 2 ballast
    for (u32 i = 0; i < materials; ++i)
    {
        const SGameMtl* m = GMLib.GetMaterialByIdx(u16(i));
        if (!m)
            continue;
        pcstr name = short_name(m->m_Name.c_str());
        const bool liquid_passable = m->Flags.test(SGameMtl::flLiquid) && m->Flags.test(SGameMtl::flPassable);
        const bool passable =
            m->Flags.test(SGameMtl::flPassable) || in_list(lists.skip, name) || in_list(lists.trunk, name);
        u32 f = i & 0xFFFFu;
        if (passable)
            f |= k_flag_passable;
        if (liquid_passable)
            f |= k_flag_water;
        if (!passable && in_list(lists.road, name))
            f |= k_flag_road;
        mflags[i] = f;
        mkind[i] = in_list(lists.rail, name) ? 1 : (in_list(lists.ballast, name) ? 2 : 0);
    }

    const u32 count = u32(model.get_tris_count());
    const CDB::TRI* tris = model.get_tris();
    const Fvector* verts = model.get_verts();
    rows.resize(size_t(count) * 4);
    xr_vector<u32> rail_tris, ballast_tris; // the ballast that is a road
    for (u32 i = 0; i < count; ++i)
    {
        const CDB::TRI& t = tris[i];
        const u32 material = t.face.material;
        u32* r = &rows[size_t(i) * 4];
        r[0] = t.verts[0];
        r[1] = t.verts[1];
        r[2] = t.verts[2];
        r[3] = material < materials ? mflags[material] : (material & 0xFFFFu);
        if (!drawn_water[i])
            r[3] &= ~k_flag_water;
        if (material >= materials || !mkind[material])
            continue;
        if (mkind[material] == 1)
            rail_tris.push_back(i);
        else if (r[3] & k_flag_road)
            ballast_tris.push_back(i);
    }
    if (rail_tris.empty() || ballast_tris.empty())
        return;

    // Rails: rail triangles lying just over ballast in a 4 m cell or its neighbours.
    const u32 rx = u32(std::ceil((bounds.vMax.x - bounds.vMin.x) / k_rail_cell)) + 1;
    const u32 rz = u32(std::ceil((bounds.vMax.z - bounds.vMin.z) / k_rail_cell)) + 1;
    const auto cell_of = [&](const Fvector& p) {
        const int x = clampr(int((p.x - bounds.vMin.x) / k_rail_cell), 0, int(rx) - 1);
        const int z = clampr(int((p.z - bounds.vMin.z) / k_rail_cell), 0, int(rz) - 1);
        return std::pair<int, int>{x, z};
    };
    xr_vector<float> gmin(size_t(rx) * rz, flt_max), gmax(size_t(rx) * rz, -flt_max);
    for (const u32 i : ballast_tris)
    {
        const Fvector c = centroid(tris[i], verts);
        const auto [x, z] = cell_of(c);
        const size_t k = size_t(z) * rx + x;
        gmin[k] = std::min(gmin[k], c.y);
        gmax[k] = std::max(gmax[k], c.y);
    }
    xr_vector<u8> rail(size_t(rx) * rz, 0);
    for (const u32 i : rail_tris)
    {
        const Fvector c = centroid(tris[i], verts);
        const auto [x, z] = cell_of(c);
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                const int nx = x + dx, nz = z + dz;
                if (nx < 0 || nz < 0 || nx >= int(rx) || nz >= int(rz))
                    continue;
                const size_t k = size_t(nz) * rx + nx;
                if (gmax[k] >= gmin[k] && c.y >= gmin[k] - lists.rail_below && c.y <= gmax[k] + lists.rail_above)
                    rail[size_t(z) * rx + x] = 1;
            }
        }
    }
    // Dilation, separable: a square of the given half-width.
    const int r = int(std::ceil(lists.rail_dilation / k_rail_cell));
    xr_vector<u8> tmp(rail.size(), 0);
    for (u32 z = 0; z < rz; ++z)
        for (u32 x = 0; x < rx; ++x)
            for (int d = -r; d <= r && !tmp[size_t(z) * rx + x]; ++d)
            {
                const int sx = int(x) + d;
                if (sx >= 0 && sx < int(rx) && rail[size_t(z) * rx + sx])
                    tmp[size_t(z) * rx + x] = 1;
            }
    for (u32 z = 0; z < rz; ++z)
        for (u32 x = 0; x < rx; ++x)
        {
            u8 v = 0;
            for (int d = -r; d <= r && !v; ++d)
            {
                const int sz = int(z) + d;
                if (sz >= 0 && sz < int(rz) && tmp[size_t(sz) * rx + x])
                    v = 1;
            }
            rail[size_t(z) * rx + x] = v;
        }
    u32 cleared = 0;
    for (const u32 i : ballast_tris)
    {
        const auto [x, z] = cell_of(centroid(tris[i], verts));
        if (rail[size_t(z) * rx + x])
        {
            rows[size_t(i) * 4 + 3] &= ~k_flag_road;
            ++cleared;
        }
    }
    if (cleared)
        Msg("* [ground] %u ballast triangles along rails are not road", cleared);
}

// The CPU index of the triangles the window rasterises (everything but the passable non-water ones).
void build_index(const xr_vector<u32>& rows)
{
    const Fvector2 size{g.bounds.vMax.x - g.bounds.vMin.x, g.bounds.vMax.z - g.bounds.vMin.z};
    g.cells_x = std::max(1u, u32(std::ceil(size.x / k_cell)));
    g.cells_z = std::max(1u, u32(std::ceil(size.y / k_cell)));
    const u32 cells = g.cells_x * g.cells_z;
    struct Span
    {
        u32 tri, first; // the triangle and its first cell
        u16 wide, deep; // how many cells past that one it reaches
    };
    const auto span_of = [cells_x = int(g.cells_x), cells_z = int(g.cells_z), low = g.bounds.vMin](u32 i) {
        const CDB::TRI& t = g.cpu_tris[i];
        const Fvector& a = g.cpu_verts[t.verts[0]];
        const Fvector& b = g.cpu_verts[t.verts[1]];
        const Fvector& c = g.cpu_verts[t.verts[2]];
        const float mnx = std::min(a.x, std::min(b.x, c.x)), mxx = std::max(a.x, std::max(b.x, c.x));
        const float mnz = std::min(a.z, std::min(b.z, c.z)), mxz = std::max(a.z, std::max(b.z, c.z));
        const int x0 = clampr(int((mnx - low.x) / k_cell), 0, cells_x - 1);
        const int x1 = clampr(int((mxx - low.x) / k_cell), 0, cells_x - 1);
        const int z0 = clampr(int((mnz - low.z) / k_cell), 0, cells_z - 1);
        const int z1 = clampr(int((mxz - low.z) / k_cell), 0, cells_z - 1);
        return Span{i, u32(z0) * u32(cells_x) + u32(x0), u16(x1 - x0), u16(z1 - z0)};
    };
    const auto each_cell = [cells_x = g.cells_x](const Span& s, auto&& take) {
        for (u32 row = s.first, z = 0; z <= s.deep; ++z, row += cells_x)
            for (u32 x = 0; x <= s.wide; ++x)
                take(row + x);
    };
    const auto rasterised = [&rows](u32 i) {
        const u32 f = rows[size_t(i) * 4 + 3];
        return !(f & k_flag_passable) || (f & k_flag_water);
    };

    g.cell_first.assign(size_t(cells) + 1, 0);
    xr_vector<Span> spans;
    spans.reserve(g.tri_count);
    for (u32 i = 0; i < g.tri_count; ++i)
    {
        if (!rasterised(i))
            continue;
        spans.push_back(span_of(i));
        each_cell(spans.back(), [counts = g.cell_first.data() + 1](u32 cell) { ++counts[cell]; });
    }
    for (u32 c = 0; c < cells; ++c)
        g.cell_first[c + 1] += g.cell_first[c];
    g.cell_tris.resize(g.cell_first[cells]);
    xr_vector<u32> fill(g.cell_first.begin(), g.cell_first.end() - 1);
    for (const Span& s : spans)
        each_cell(s, [&fill, &s, tris = g.cell_tris.data()](u32 cell) { tris[fill[cell]++] = s.tri; });
    g.tri_mark.assign(g.tri_count, 0);
    g.mark = 0;
}

bool raw_buffer(const void* data, u32 bytes, gvk::Buffer*& buffer, gvk::ShaderResourceView*& srv)
{
    gvk::BufferDesc desc{};
    desc.ByteWidth = (bytes + 3) & ~3u;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    const gvk::SubresourceData init{data, 0, 0};
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = desc.ByteWidth / 4;
    return gvk::Succeeded(HW.pDevice->CreateBuffer(&desc, &init, &buffer)) && buffer &&
        gvk::Succeeded(HW.pDevice->CreateShaderResourceView(buffer, &view, &srv));
}

void release_cdb()
{
    release(g.verts_srv);
    release(g.verts);
    release(g.tris_srv);
    release(g.tris);
    g.tri_count = 0;
    g.model = nullptr;
    g.cpu_verts = nullptr;
    g.cpu_tris = nullptr;
    g.cells_x = g.cells_z = 0;
    g.cell_first.clear();
    g.cell_first.shrink_to_fit();
    g.cell_tris.clear();
    g.cell_tris.shrink_to_fit();
    g.tri_mark.clear();
    g.tri_mark.shrink_to_fit();
    g.tri_flags.clear();
    g.tri_flags.shrink_to_fit();
    g.work_cpu.clear();
    g.work_cpu.shrink_to_fit();
    g.work.destroy();
}

void window_placeholders()
{
    g.raw_solid.placeholder(k_name_raw_solid, gvk::FORMAT_R32_UINT);
    g.raw_water.placeholder(k_name_raw_water, gvk::FORMAT_R32_UINT);
    g.raw_low.placeholder(k_name_raw_low, gvk::FORMAT_R32_UINT);
    g.top.placeholder(k_name_top, gvk::FORMAT_R32_FLOAT);
    g.base.placeholder(k_name_base, gvk::FORMAT_R32G32B32A32_FLOAT);
    g.shore.placeholder(k_name_shore, gvk::FORMAT_R32G32B32A32_FLOAT);
    g.n = 0;
    g.texel = 0.f;
    g.valid = false;
}

bool window_create()
{
    const u32 n = g_snow_ground->side[g.preset];
    const bool ok = g.raw_solid.create(k_name_raw_solid, n, n, gvk::FORMAT_R32_UINT, true) &&
        g.raw_water.create(k_name_raw_water, n, n, gvk::FORMAT_R32_UINT, true) &&
        g.raw_low.create(k_name_raw_low, n, n, gvk::FORMAT_R32_UINT, true) &&
        g.top.create(k_name_top, n, n, gvk::FORMAT_R32_FLOAT, true) &&
        g.base.create(k_name_base, n, n, gvk::FORMAT_R32G32B32A32_FLOAT, true) &&
        g.shore.create(k_name_shore, n, n, gvk::FORMAT_R32G32B32A32_FLOAT, true);
    if (!ok)
    {
        Msg("! [ground] the %ux%u window could not be created", n, n);
        window_placeholders();
        return false;
    }
    g.n = n;
    g.texel = g_snow_ground->texel[g.preset];
    g.valid = false;
    return true;
}

bool ensure_shaders()
{
    if (g.shaders_tried)
        return g.shaders_ok;
    g.shaders_tried = true;
    g.shaders_ok = g.clear.create("da_snow_clear", {}) && g.raster.create("da_ground_raster", {}) &&
        g.resolve.create("da_ground_resolve", {{"s_gr_solid", k_name_raw_solid}, {"s_gr_water", k_name_raw_water},
                                                  {"s_gr_low", k_name_raw_low}, {"s_gr_ground", k_name_terrain},
                                                  {"s_gr_walk", k_name_walk}, {"s_gr_overhang", k_name_overhang}}) &&
        g.terrain.create("da_ground_voxel", {});
    if (!g.shaders_ok)
        Msg("! [ground] the ground window's compute shaders are missing from the content: no snow base");
    return g.shaders_ok;
}

// The raster work of one strip: every listed triangle near it once, split into 32 x 32 texel chunks.
void gather(const Rect& r)
{
    if (++g.mark == 0)
    {
        std::fill(g.tri_mark.begin(), g.tri_mark.end(), 0u);
        g.mark = 1;
    }
    if (!g.tri_count)
        return;
    const float t = g.texel;
    const float grow = 0.70711f * t;
    const int cx0 = clampr(int((r.x0 * t - grow - g.bounds.vMin.x) / k_cell), 0, int(g.cells_x) - 1);
    const int cx1 = clampr(int((r.x1 * t + grow - g.bounds.vMin.x) / k_cell), 0, int(g.cells_x) - 1);
    const int cz0 = clampr(int((r.z0 * t - grow - g.bounds.vMin.z) / k_cell), 0, int(g.cells_z) - 1);
    const int cz1 = clampr(int((r.z1 * t + grow - g.bounds.vMin.z) / k_cell), 0, int(g.cells_z) - 1);
    if (r.x1 * t + grow < g.bounds.vMin.x || r.x0 * t - grow > g.bounds.vMax.x || r.z1 * t + grow < g.bounds.vMin.z ||
        r.z0 * t - grow > g.bounds.vMax.z)
        return;
    for (int cz = cz0; cz <= cz1; ++cz)
    {
        for (int cx = cx0; cx <= cx1; ++cx)
        {
            const size_t cell = size_t(cz) * g.cells_x + cx;
            for (u32 k = g.cell_first[cell]; k < g.cell_first[cell + 1]; ++k)
            {
                const u32 i = g.cell_tris[k];
                if (g.tri_mark[i] == g.mark)
                    continue;
                g.tri_mark[i] = g.mark;
                const CDB::TRI& tri = g.cpu_tris[i];
                const Fvector& a = g.cpu_verts[tri.verts[0]];
                const Fvector& b = g.cpu_verts[tri.verts[1]];
                const Fvector& c = g.cpu_verts[tri.verts[2]];
                const int lx = std::max(r.x0, int(std::floor((std::min(a.x, std::min(b.x, c.x)) - grow) / t)));
                const int lz = std::max(r.z0, int(std::floor((std::min(a.z, std::min(b.z, c.z)) - grow) / t)));
                const int hx = std::min(r.x1, int(std::floor((std::max(a.x, std::max(b.x, c.x)) + grow) / t)) + 1);
                const int hz = std::min(r.z1, int(std::floor((std::max(a.z, std::max(b.z, c.z)) + grow) / t)) + 1);
                for (int z = lz; z < hz; z += k_chunk)
                {
                    for (int x = lx; x < hx; x += k_chunk)
                    {
                        g.work_cpu.push_back(i);
                        g.work_cpu.push_back(u32(x - r.x0) | (u32(z - r.z0) << 16));
                    }
                }
            }
        }
    }
}

void clear_rect(CBackend& cmd, const Texture& map, const Rect& r)
{
    dispatch(cmd, g.clear, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {}, {map.uav}, [&] {
        cmd.set_c("da_sn_rect", float(r.x0), float(r.z0), float(r.width()), float(r.height()));
        cmd.set_c("da_sn_clear", float(g.n), 0.f, 0.f, 0.f);
    });
}

void raster_rect(CBackend& cmd, const Rect& r)
{
    g.work_cpu.clear();
    gather(r);
    const u32 items = u32(g.work_cpu.size() / 2);
    if (!items)
        return;
    if (!g.work.reserve(items, 8, true))
    {
        Msg("! [ground] no buffer for %u raster items", items);
        return;
    }
    g.work.upload(cmd, g.work_cpu.data(), items);
    constexpr u32 per_dispatch = 65535u * 64u;
    for (u32 first = 0; first < items; first += per_dispatch)
    {
        const u32 groups = (std::min(items - first, per_dispatch) + 63) / 64;
        dispatch(cmd, g.raster, groups, 1, 1, {{8, g.verts_srv}, {9, g.tris_srv}, {10, g.work.srv}},
            {g.raw_solid.uav, g.raw_water.uav, g.raw_low.uav}, [&] {
                cmd.set_c("da_gr_rect", float(r.x0), float(r.z0), float(r.x1), float(r.z1));
                cmd.set_c("da_gr_win", g.texel, 1.f / g.texel, float(g.n), float(items));
                cmd.set_c("da_gr_base", float(first), 0.f, 0.f, 0.f);
            });
    }
}

void voxel_rect(CBackend& cmd, const Rect& r)
{
    if (!g.voxel.heights)
        return;
    dispatch(cmd, g.terrain, u32(r.width() + 7) / 8, u32(r.height() + 7) / 8, 1, {{kVoxelHeightsSlot, g.voxel.heights}},
        {g.raw_solid.uav, g.raw_low.uav}, [&] {
            cmd.set_c("da_gr_rect", float(r.x0), float(r.z0), float(r.x1), float(r.z1));
            cmd.set_c("da_gr_win", g.texel, 0.f, float(g.n), 0.f);
            da_voxel_ground_constants(cmd, g.voxel);
        });
}

void resolve_rect(CBackend& cmd, const Rect& r, const Rect& window)
{
    const Rect o{std::max(r.x0 - k_apron, window.x0), std::max(r.z0 - k_apron, window.z0),
        std::min(r.x1 + k_apron, window.x1), std::min(r.z1 + k_apron, window.z1)};
    if (o.empty())
        return;
    const float radius = g.texel <= 0.26f ? 2.f : 1.f;
    // the ground under the covers and the covers themselves are the bake's
    Fvector4 level_xf, level_y;
    da_snow_level_terrain(level_xf, level_y);
    dispatch(cmd, g.resolve, u32(o.width() + 15) / 16, u32(o.height() + 15) / 16, 1, {{kVoxelHeightsSlot, g.voxel.heights}},
        {g.top.uav, g.base.uav, g.shore.uav}, [&] {
        cmd.set_c("da_gr_rect", float(o.x0), float(o.z0), float(o.x1), float(o.z1));
        cmd.set_c("da_gr_win", g.texel, 1.f / g.texel, float(g.n), radius);
        cmd.set_c("da_gr_valid", float(window.x0), float(window.z0), float(window.x1), float(window.z1));
        cmd.set_c("da_gr_level", level_xf);
        cmd.set_c("da_gr_lvl", level_y.x, level_y.y, 0.f, 0.f);
        da_voxel_ground_constants(cmd, g.voxel);
    });
}

// ---- snow shells ------------------------------------------------------------------------------------------

// A face far over the terrain carries a shell: a roof, a bus, a trailer, a container. A lower cover's top (a block, a car,
// a stump) keeps the layer's cover on its drawn surface: a collision box stood a sheet of snow off it, crumpled and torn
// at the edges. So does an island of faces that is no broad, smooth surface: a shell there showed the collision's
// simplifications - stacked sheets on a bus, a triangle of snow in a fence's gap. What is what: [engine_snow_roofs].
constexpr float k_shell_cell = 32.f; // metres per side of a chunk's cell

struct ShellVert
{
    Fvector4 p; // xyz on the face, w metres to the nearest open edge (0 under a cover above)
    Fvector4 n; // the face's normal x, z (y up and positive), the direction away from that edge x, z
};

void shells_release()
{
    release(g.shell_vb);
    release(g.shell_ib);
    g.shell_geom = nullptr;
    g.shell_chunks.clear();
}

// A field at a world position, bilinear over the texel centres; nothing outside.
float field_at(const SSnowField& f, const xr_vector<float>& v, float x, float z)
{
    const float fx = (x - f.origin.x) / f.texel - 0.5f, fz = (z - f.origin.y) / f.texel - 0.5f;
    const int x0 = iFloor(fx), z0 = iFloor(fz);
    const float tx = fx - float(x0), tz = fz - float(z0);
    const auto at = [&](int xi, int zi) {
        xi = clampr(xi, 0, int(f.dim_x) - 1);
        zi = clampr(zi, 0, int(f.dim_z) - 1);
        return v[size_t(zi) * f.dim_x + xi];
    };
    return (at(x0, z0) * (1.f - tx) + at(x0 + 1, z0) * tx) * (1.f - tz) + (at(x0, z0 + 1) * (1.f - tx) + at(x0 + 1, z0 + 1) * tx) * tz;
}

// A solid surface over p: a floor under a roof, a lower roof under an eave.
bool covered_at(CDB::MODEL* model, const Fvector& p)
{
    CDB::COLLIDER xrc;
    xrc.ray_query(0, model, Fvector{p.x, p.y + 0.05f, p.z}, Fvector{0.f, 1.f, 0.f}, g_snow_roofs->cover_height);
    for (size_t r = 0; r < xrc.r_count(); ++r)
    {
        const u32 id = u32(xrc.r_begin()[r].id);
        if (id < g.tri_count && !(g.tri_flags[id] & (k_flag_passable | k_flag_water)))
            return true;
    }
    return false;
}

// Whether the bake knows of a cover within a texel of xz (the window's resolve reads the covers so too): without one
// everything there is ground.
bool cover_near(const SSnowField& f, float x, float z)
{
    const int cx = iFloor((x - f.origin.x) / f.texel), cz = iFloor((z - f.origin.y) / f.texel);
    for (int sz = std::max(cz - 1, 0); sz <= std::min(cz + 1, int(f.dim_z) - 1); ++sz)
        for (int sx = std::max(cx - 1, 0); sx <= std::min(cx + 1, int(f.dim_x) - 1); ++sx)
            if (f.cover[size_t(sz) * f.dim_x + sx])
                return true;
    return false;
}

// A surface the level's AI walks on at about y round xz (the 3 x 3 texels of the bake's nodes): a deck, ground.
bool walked_at(const SSnowField& f, float x, float z, float y)
{
    if (f.walk.size() != size_t(f.dim_x) * f.dim_z)
        return false;
    const int cx = iFloor((x - f.origin.x) / f.texel), cz = iFloor((z - f.origin.y) / f.texel);
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx)
        {
            const int sx = cx + dx, sz = cz + dz;
            const size_t j = size_t(sz) * f.dim_x + sx;
            if (sx >= 0 && sz >= 0 && sx < int(f.dim_x) && sz < int(f.dim_z) && da_snow_walkable(y, f.walk[j]) &&
                da_snow_deck_node(f.walk[j], f.ground[j]))
                return true;
        }
    return false;
}

// Squared distance from p to the segment ab, and its nearest point.
float seg_dist2(const Fvector& p, const Fvector& a, const Fvector& b, Fvector& q)
{
    Fvector ab;
    ab.sub(b, a);
    const float l2 = ab.square_magnitude();
    const float t = l2 > 1e-12f ? clampr((p.x - a.x) * ab.x + (p.y - a.y) * ab.y + (p.z - a.z) * ab.z, 0.f, l2) / l2 : 0.f;
    q.mad(a, ab, t);
    return p.distance_to_sqr(q);
}

} // namespace

struct DaGroundShells
{
    xr_vector<ShellVert> verts;
    xr_vector<u16> indices;
    gvk::Buffer* vb = nullptr;
    gvk::Buffer* ib = nullptr;
    xr_vector<Ground::ShellChunk> chunks;
};

namespace
{
// Off the main thread, the collision mesh's arrays held (g_cpu_readers): the shells into `out`.
void shells_build(const SSnowField& f, DaGroundShells& out)
{
    const size_t cells = size_t(f.dim_x) * f.dim_z;
    if (!g.cpu_tris || !g.cpu_verts || f.ground.size() != cells || f.top.size() != cells || f.cover.size() != cells ||
        g.tri_flags.size() != g.tri_count)
        return;
    CDB::MODEL* model = g.model;
    if (!model)
        return;
    CTimer timer;
    timer.Start();
    const SnowRoofs& rules = *g_snow_roofs;

    // 1. The faces snow lies on over the ground: solid, facing up, of a cover of the bake, every
    //    corner over the ground and the face's middle well over it.
    struct Face
    {
        u32 v[3]; // welded corners
        u32 cell;
        Fvector n;
        float area;
    };
    xr_vector<Face> faces;
    xr_vector<Fvector> wv; // welded positions
    xr_flat_hash_map<u64, u32> weld;
    const auto weld_of = [&](const Fvector& p) {
        const auto q = [](float x) { return u64(s64(std::floor(x * 100.f + 0.5f)) + (s64(1) << 20)) & 0x1FFFFFu; };
        const u64 key = q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
        const auto [it, added] = weld.emplace(key, u32(wv.size()));
        if (added)
            wv.push_back(p);
        return it->second;
    };
    const u32 cx = std::max(1u, u32(std::ceil((g.bounds.vMax.x - g.bounds.vMin.x) / k_shell_cell)));
    for (u32 i = 0; i < g.tri_count; ++i)
    {
        if (g.tri_flags[i] & (k_flag_passable | k_flag_water))
            continue;
        const CDB::TRI& t = g.cpu_tris[i];
        const Fvector& a = g.cpu_verts[t.verts[0]];
        const Fvector& b = g.cpu_verts[t.verts[1]];
        const Fvector& c = g.cpu_verts[t.verts[2]];
        Fvector n;
        n.mknormal(a, b, c);
        if (!(n.y >= rules.steepest))
            continue;
        const Fvector m = centroid(t, g.cpu_verts);
        if (!cover_near(f, m.x, m.z) || m.y - field_at(f, f.ground, m.x, m.z) < rules.over_ground)
            continue;
        const float least = rules.corner_over_ground;
        if (a.y - field_at(f, f.ground, a.x, a.z) < least || b.y - field_at(f, f.ground, b.x, b.z) < least ||
            c.y - field_at(f, f.ground, c.x, c.z) < least)
            continue;
        // a deck the AI walks beside a cover is ground (the grid's, with its trails)
        if (walked_at(f, m.x, m.z, m.y))
            continue;
        // a face under another surface (a floor under a roof): the 1 m top field first, a ray to be sure
        if (field_at(f, f.top, m.x, m.z) > m.y + rules.cover_from && covered_at(model, m))
            continue;
        const u32 ix = clampr(u32((m.x - g.bounds.vMin.x) / k_shell_cell), 0u, cx - 1);
        const u32 iz = u32(std::max((m.z - g.bounds.vMin.z) / k_shell_cell, 0.f));
        const float area = 0.5f * Fvector().crossproduct(Fvector().sub(b, a), Fvector().sub(c, a)).magnitude();
        const u32 wa = weld_of(a), wb = weld_of(b), wc = weld_of(c);
        // (welded into a sliver: its zero-length edge would count as open, a pit in the middle of a roof)
        if (wa == wb || wb == wc || wc == wa)
            continue;
        faces.push_back({{wa, wb, wc}, iz * cx + ix, n, area});
    }
    if (faces.empty())
        return;
    const u32 faces_all = u32(faces.size());

    // 2. Islands of faces joined by their edges; only the broad, smooth ones keep their faces.
    const auto edge_key = [](u32 a, u32 b) { return a < b ? (u64(a) << 32) | b : (u64(b) << 32) | a; };
    xr_flat_hash_map<u64, std::pair<u32, u32>> edge_faces; // first face, uses
    xr_vector<u32> parent(faces.size());
    for (u32 i = 0; i < parent.size(); ++i)
        parent[i] = i;
    const auto root = [&](u32 i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    xr_vector<float> crease(faces.size(), 0.f);
    for (u32 i = 0; i < faces.size(); ++i)
    {
        for (int e = 0; e < 3; ++e)
        {
            const u32 a = faces[i].v[e], b = faces[i].v[(e + 1) % 3];
            auto [it, added] = edge_faces.emplace(edge_key(a, b), std::pair<u32, u32>{i, 0u});
            ++it->second.second;
            if (added)
                continue;
            const u32 j = it->second.first;
            parent[root(i)] = root(j);
            if (faces[i].n.dotproduct(faces[j].n) < rules.crease_cosine)
                crease[i] += wv[a].distance_to(wv[b]);
        }
    }
    struct Island
    {
        float area = 0.f, open = 0.f, crease = 0.f;
    };
    xr_flat_hash_map<u32, Island> islands;
    for (u32 i = 0; i < faces.size(); ++i)
    {
        Island& is = islands[root(i)];
        is.area += faces[i].area;
        is.crease += crease[i];
        for (int e = 0; e < 3; ++e)
            if (edge_faces[edge_key(faces[i].v[e], faces[i].v[(e + 1) % 3])].second == 1)
                is.open += wv[faces[i].v[e]].distance_to(wv[faces[i].v[(e + 1) % 3]]);
    }
    u32 kept_islands = 0;
    for (auto& [r, is] : islands)
    {
        const bool keep = is.area >= rules.least_area && is.area >= rules.least_width * is.open &&
            is.crease <= rules.most_creases * is.area;
        is.area = keep ? 1.f : 0.f;
        kept_islands += keep ? 1 : 0;
    }
    {
        xr_vector<Face> kept;
        for (u32 i = 0; i < faces.size(); ++i)
            if (islands[root(i)].area > 0.f)
                kept.push_back(faces[i]);
        faces.swap(kept);
    }
    if (faces.empty())
        return;

    // Open edges: used by one face only. Their segments go to a 1 m hash for the distance below.
    xr_flat_hash_map<u64, u32> edge_use;
    for (const Face& fc : faces)
        for (int e = 0; e < 3; ++e)
            ++edge_use[edge_key(fc.v[e], fc.v[(e + 1) % 3])];
    xr_vector<std::pair<u32, u32>> open;
    for (const auto& [key, uses] : edge_use)
        if (uses == 1)
            open.emplace_back(u32(key >> 32), u32(key & 0xFFFFFFFFu));
    // A segment's 1 m cells within `margin` of it: sampled every half metre along it (a long diagonal edge's
    // bounding box held tens of thousands of cells, every query running through far segments).
    const auto hkey = [](int x, int z) { return (u64(u32(x + (1 << 20))) << 32) | u32(z + (1 << 20)); };
    const auto hash_segments = [&](float margin, xr_flat_hash_map<u64, xr_vector<u32>>& hash) {
        xr_vector<u64> keys;
        for (u32 s = 0; s < open.size(); ++s)
        {
            const Fvector& a = wv[open[s].first];
            const Fvector& b = wv[open[s].second];
            const int steps = std::max(1, iCeil(a.distance_to(b) / 0.5f));
            const float r = margin + 0.25f;
            keys.clear();
            for (int k = 0; k <= steps; ++k)
            {
                const Fvector p = Fvector().lerp(a, b, float(k) / float(steps));
                for (int z = iFloor(p.z - r); z <= iFloor(p.z + r); ++z)
                    for (int x = iFloor(p.x - r); x <= iFloor(p.x + r); ++x)
                        keys.push_back(hkey(x, z));
            }
            std::sort(keys.begin(), keys.end());
            keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
            for (const u64 key : keys)
                hash[key].push_back(s);
        }
    };
    // A T-junction (a face's edge along two of its neighbour's, the panels' seams the collision left unwelded)
    // is no open edge: its middle lies on another open edge running the same way. Left open, the snow sank to the
    // roof along every such seam.
    {
        xr_flat_hash_map<u64, xr_vector<u32>> along;
        hash_segments(0.f, along);
        xr_vector<u8> seam(open.size(), 0);
        for (u32 s = 0; s < open.size(); ++s)
        {
            const Fvector& a = wv[open[s].first];
            const Fvector& b = wv[open[s].second];
            const Fvector mid = Fvector().add(a, b).mul(0.5f);
            const Fvector dir = Fvector().sub(b, a).normalize_safe();
            const auto it = along.find(hkey(iFloor(mid.x), iFloor(mid.z)));
            if (it == along.end())
                continue;
            for (const u32 t : it->second)
            {
                if (t == s)
                    continue;
                const Fvector& c = wv[open[t].first];
                const Fvector& e = wv[open[t].second];
                Fvector q;
                if (seg_dist2(mid, c, e, q) < 1e-4f && _abs(dir.dotproduct(Fvector().sub(e, c).normalize_safe())) > 0.999f)
                {
                    seam[s] = 1;
                    break;
                }
            }
        }
        u32 kept = 0;
        for (u32 s = 0; s < open.size(); ++s)
            if (!seam[s])
                open[kept++] = open[s];
        open.resize(kept);
    }
    xr_flat_hash_map<u64, xr_vector<u32>> seg_hash;
    hash_segments(rules.edge_reach, seg_hash);

    // The distance from p to the nearest open edge (capped at the reach), and the way away from it.
    const auto edge_dist = [&](const Fvector& p, Fvector* away) {
        float best = rules.edge_reach * rules.edge_reach;
        if (away)
            away->set(0.f, 0.f, 0.f);
        const auto it = seg_hash.find(hkey(iFloor(p.x), iFloor(p.z)));
        if (it != seg_hash.end())
        {
            for (const u32 s : it->second)
            {
                Fvector q;
                const float d2 = seg_dist2(p, wv[open[s].first], wv[open[s].second], q);
                if (d2 < best)
                {
                    best = d2;
                    if (away)
                        away->set(p.x - q.x, 0.f, p.z - q.z);
                }
            }
        }
        return _sqrt(best);
    };

    // 3. Each face cut into triangles no longer than the step near its open edges (the rounding lives there;
    //    a face far from every open edge stays whole: its snow is flat). An edge's points depend on the edge
    //    alone (its count from its length and its distance to an open edge, its points from its two corners),
    //    and a row of the face's own lattice snaps onto them, so faces sharing an edge share its vertices: no
    //    cracks. By cells, in chunks.
    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.cell < b.cell; });
    xr_vector<ShellVert> verts;
    xr_vector<u16> indices;
    xr_vector<Fvector> nsum;
    // A vertex's lattice key; corners' and edge points' normals sum over every face round them, whichever chunk
    // drew it (a seam between chunks keeps one normal and one height: no crack along a ridge or a valley).
    xr_vector<u64> vkey;
    xr_flat_hash_map<u64, Fvector> shared_n;
    xr_flat_hash_map<u64, u16> local;
    Ground::ShellChunk chunk{};
    const auto chunk_begin = [&] {
        chunk = {};
        chunk.box.invalidate();
        chunk.base_vertex = u32(verts.size());
        chunk.first_index = u32(indices.size());
        local.clear();
    };
    const auto chunk_end = [&] {
        chunk.vcount = u32(verts.size()) - chunk.base_vertex;
        chunk.tris = (u32(indices.size()) - chunk.first_index) / 3;
        if (chunk.tris)
            out.chunks.push_back(chunk);
    };
    chunk_begin();
    const u32 most_vertices = rules.vertices << 20;
    u32 cell = faces.front().cell;
    u64 interior = 0;
    u32 dropped = 0, capped = 0;
    for (const Face& fc : faces)
    {
        const Fvector& A = wv[fc.v[0]];
        const Fvector& B = wv[fc.v[1]];
        const Fvector& C = wv[fc.v[2]];
        const auto count = [&](const Fvector& p, const Fvector& q) {
            const Fvector mid = Fvector().add(p, q).mul(0.5f);
            const bool close = std::min(edge_dist(p, nullptr), std::min(edge_dist(q, nullptr), edge_dist(mid, nullptr))) < rules.edge_reach;
            if (!close)
                return 1;
            const int want = iCeil(p.distance_to(q) / rules.edge_step);
            capped += want > rules.edge_segments ? 1 : 0;
            return clampr(want, 1, rules.edge_segments);
        };
        const int nab = count(A, B), nbc = count(B, C), nca = count(C, A);
        const int nn = std::max(nab, std::max(nbc, nca));
        // the vertices this face may add: the whole lattice at most
        if (fc.cell != cell || verts.size() - chunk.base_vertex + size_t((nn + 1) * (nn + 2) / 2) > 65535)
        {
            chunk_end();
            chunk_begin();
            cell = fc.cell;
        }
        if (verts.size() + size_t((nn + 1) * (nn + 2) / 2) > most_vertices)
        {
            ++dropped;
            continue;
        }
        Fvector fn;
        fn.mknormal(A, B, C);
        const float area = Fvector().crossproduct(Fvector().sub(B, A), Fvector().sub(C, A)).magnitude();
        // a lattice point's key and position: corners by their welded index, edge points by their edge's
        // corners and step, inner points by the face
        const auto edge_point = [&](u32 ia, u32 ib, const Fvector& pa, const Fvector& pb, int ne, float t, Fvector& p) {
            int k = iFloor(t * float(ne) + 0.5f);
            if (k == 0)
            {
                p = pa;
                return (u64(1) << 62) | ia;
            }
            if (k == ne)
            {
                p = pb;
                return (u64(1) << 62) | ib;
            }
            // in the edge's own order: both faces on it compute the same point to the last bit
            const bool flip = ia > ib;
            if (flip)
            {
                std::swap(ia, ib);
                k = ne - k;
            }
            p.lerp(flip ? pb : pa, flip ? pa : pb, float(k) / float(ne));
            return (u64(2) << 62) | (u64(ia & 0xFFFFFFu) << 32) | (u64(ib & 0xFFFFFFu) << 8) | u64(k);
        };
        const auto vertex = [&](int i, int j) -> u16 {
            Fvector p;
            u64 key;
            if (i == 0 && j == 0)
                p = A, key = (u64(1) << 62) | fc.v[0];
            else if (j == 0)
                key = edge_point(fc.v[0], fc.v[1], A, B, nab, float(i) / float(nn), p);
            else if (i == 0)
                key = edge_point(fc.v[2], fc.v[0], C, A, nca, 1.f - float(j) / float(nn), p);
            else if (i + j == nn)
                key = edge_point(fc.v[1], fc.v[2], B, C, nbc, float(j) / float(nn), p);
            else
            {
                p.set(A).mad(Fvector().sub(B, A), float(i) / float(nn)).mad(Fvector().sub(C, A), float(j) / float(nn));
                key = (u64(3) << 62) | ++interior;
            }
            const auto [it, added] = local.emplace(key, u16(verts.size() - chunk.base_vertex));
            if (added)
            {
                verts.push_back({{p.x, p.y, p.z, 0.f}, {0.f, 0.f, 0.f, 0.f}});
                nsum.push_back({0.f, 0.f, 0.f});
                vkey.push_back(key);
                chunk.box.modify(p);
            }
            nsum[chunk.base_vertex + it->second].mad(fn, area);
            if ((key >> 62) != 3)
                shared_n[key].mad(fn, area);
            return it->second;
        };
        // the lattice rows, kept in the face's winding
        xr_vector<u16> row0, row1;
        for (int j = 0; j <= nn; ++j)
        {
            row1.clear();
            for (int i = 0; i + j <= nn; ++i)
                row1.push_back(vertex(i, j));
            if (j)
            {
                for (int i = 0; i + j <= nn; ++i)
                {
                    const u16 t0[3] = {row0[i], row0[i + 1], row1[i]};
                    if (t0[0] != t0[1] && t0[1] != t0[2] && t0[0] != t0[2])
                        indices.insert(indices.end(), {t0[0], t0[1], t0[2]});
                    if (i + 1 < int(row1.size()))
                    {
                        const u16 t1[3] = {row0[i + 1], row1[i + 1], row1[i]};
                        if (t1[0] != t1[1] && t1[1] != t1[2] && t1[0] != t1[2])
                            indices.insert(indices.end(), {t1[0], t1[1], t1[2]});
                    }
                }
            }
            row0.swap(row1);
        }
    }
    chunk_end();

    // 4. Per vertex: the normal, the distance to the nearest open edge and the way away from it; a vertex
    //    under another surface (a lower roof under an eave, a balcony under the roof) is an edge itself.
    // (On the snow's own thread, no worker of the engine's pool: the system's pool takes the blocks.)
    std::atomic<u32> covered{0};
    xr_vector<size_t> blocks((verts.size() + 1023) / 1024);
    std::iota(blocks.begin(), blocks.end(), size_t(0));
    std::for_each(std::execution::par, blocks.begin(), blocks.end(), [&](const size_t block) {
        for (size_t v = block * 1024, end = std::min(v + 1024, verts.size()); v != end; ++v)
        {
            ShellVert& sv = verts[v];
            const auto shared = (vkey[v] >> 62) != 3 ? shared_n.find(vkey[v]) : shared_n.end();
            Fvector n = shared != shared_n.end() ? shared->second : nsum[v];
            n.normalize_safe();
            if (n.y < 0.2f)
                n.set(0.f, 1.f, 0.f);
            const Fvector p{sv.p.x, sv.p.y, sv.p.z};
            Fvector away;
            float dist = edge_dist(p, &away);
            if (away.square_magnitude() > 1e-10f)
                away.normalize();
            // the 1 m top field first: a ray only where something may lie over the vertex; a covered vertex is an
            // edge with no way away (its slope would lean toward a far edge)
            if (field_at(f, f.top, p.x, p.z) > p.y + rules.cover_from && covered_at(model, p))
            {
                dist = 0.f;
                away.set(0.f, 0.f, 0.f);
                ++covered;
            }
            sv.p.w = dist;
            sv.n.set(n.x, n.z, away.x, away.z);
        }
    });

    Msg("* [ground] snow shells: %u of %u faces in %u of %u islands, %u open edges, %u vertices (%u under a cover), %u "
        "triangles in %u chunks, %.1f MB, %.0f ms",
        u32(faces.size()), faces_all, kept_islands, u32(islands.size()), u32(open.size()), u32(verts.size()), covered.load(),
        u32(indices.size() / 3), u32(out.chunks.size()),
        (verts.size() * sizeof(ShellVert) + indices.size() * 2) / (1024.f * 1024.f), timer.GetElapsed_sec() * 1000.f);
    if (capped)
        Msg("* [ground] snow shells: %u edges near an open edge cut at %d segments", capped, rules.edge_segments);
    if (dropped)
        Msg("! [ground] snow shells: %u faces past the %u vertices' budget have no shell (the layer's cover there)", dropped,
            most_vertices);
    // The buffers are made once the field is let go of (da_ground_shells_upload).
    out.verts = std::move(verts);
    out.indices = std::move(indices);
}
} // namespace

void da_ground_level_load()
{
    da_ground_level_unload();
    if (!g_pWorld)
        return;
    CDB::MODEL* model = g_pWorld->ObjectSpace.GetStaticModel();
    if (!model || !model->get_tris_count() || !model->get_verts_count())
        return;

    CTimer timer;
    timer.Start();
    // (Before the lock: it shares its rays with the other threads. The level's water map, on the loading's other lane,
    // asks the same for itself.)
    const xr_vector<u8> drawn_water = env::drawn_water(*model);
    std::unique_lock lock(g_cpu_readers);
    g.bounds.invalidate();
    const Fvector* verts = model->get_verts();
    const u32 vcount = u32(model->get_verts_count());
    for (u32 i = 0; i < vcount; ++i)
        g.bounds.modify(verts[i]);
    xr_vector<u32> rows;
    build_rows(*model, g.bounds, drawn_water, rows);
    if (!raw_buffer(verts, vcount * sizeof(Fvector), g.verts, g.verts_srv) ||
        !raw_buffer(rows.data(), u32(rows.size() * sizeof(u32)), g.tris, g.tris_srv))
    {
        Msg("! [ground] the collision mesh could not be uploaded (%u triangles)", u32(model->get_tris_count()));
        release_cdb();
        return;
    }
    g.tri_count = u32(model->get_tris_count());
    g.model = model;
    g.cpu_verts = verts;
    g.cpu_tris = model->get_tris();
    g.tri_flags.resize(g.tri_count);
    for (u32 i = 0; i < g.tri_count; ++i)
        g.tri_flags[i] = rows[size_t(i) * 4 + 3];
    build_index(rows);
    Msg("* [ground] collision mesh: %u triangles, %u vertices, %.1f MB, index %u entries, %.0f ms", g.tri_count,
        vcount, (vcount * 12.f + g.tri_count * 16.f) / (1024.f * 1024.f), u32(g.cell_tris.size()),
        timer.GetElapsed_sec() * 1000.f);
}

void da_ground_level_unload()
{
    shells_release();
    {
        std::unique_lock lock(g_cpu_readers);
        release_cdb();
    }
    window_placeholders();
}

// QA (r__snow_window_probe x z dx dz count): the window's texels along a line read back next frame - the raw top, the
// snow base, its taper, shelter and opened top.
gvk::Texture2D* da_snow_fine_surface();
float da_snow_cap();
Fvector4 da_snow_fine_xf();

namespace
{
struct SProbeReq
{
    float x, z, dx, dz;
    int count;
} g_probe_req{};
bool g_probe_pending = false;

float read_texel(gvk::Texture2D* src, gvk::Format fmt, int ax, int az, u32 comp)
{
    gvk::Texture2DDesc d{};
    d.Width = 1;
    d.Height = 1;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = fmt;
    d.SampleDesc.Count = 1;
    d.Usage = gvk::USAGE_STAGING;
    d.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    gvk::Texture2D* st = nullptr;
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&d, nullptr, &st)) || !st)
        return -99999.f;
    gvk::Context* ctx = HW.get_context(HW.IMM_CTX_ID);
    gvk::Box box{u32(ax), u32(az), 0, u32(ax) + 1, u32(az) + 1, 1};
    ctx->CopySubresourceRegion(st, 0, 0, 0, 0, src, 0, &box);
    float v = -99999.f;
    gvk::MappedSubresource m{};
    if (gvk::Succeeded(ctx->Map(st, 0, gvk::MAP_READ, 0, &m)))
    {
        v = static_cast<const float*>(m.pData)[comp];
        ctx->Unmap(st, 0);
    }
    st->Release();
    return v;
}

void window_probe()
{
    g_probe_pending = false;
    if (!g.valid || !g.n || !g.base.surface || !g.top.surface)
    {
        Msg("! [qa] window probe: no window");
        return;
    }
    for (int i = 0; i < g_probe_req.count; ++i)
    {
        const float x = g_probe_req.x + g_probe_req.dx * float(i), z = g_probe_req.z + g_probe_req.dz * float(i);
        const int tx = iFloor(x / g.texel), tz = iFloor(z / g.texel), n = int(g.n);
        const int ax = ((tx % n) + n) % n, az = ((tz % n) + n) % n;
        const float top = read_texel(g.top.surface, gvk::FORMAT_R32_FLOAT, ax, az, 0);
        float b[4];
        for (u32 c = 0; c < 4; ++c)
            b[c] = read_texel(g.base.surface, gvk::FORMAT_R32G32B32A32_FLOAT, ax, az, c);
        // the fine depth there (low 16 bits, unorm over the cap)
        float fine = -1.f;
        const Fvector4 fx = da_snow_fine_xf();
        if (gvk::Texture2D* fs = da_snow_fine_surface(); fs && fx.y > 1.f)
        {
            const int fn = int(fx.y), fxi = iFloor(x * fx.x), fzi = iFloor(z * fx.x);
            const float raw = read_texel(fs, gvk::FORMAT_R32_UINT, ((fxi % fn) + fn) % fn, ((fzi % fn) + fn) % fn, 0);
            u32 bits;
            std::memcpy(&bits, &raw, 4);
            fine = float(bits & 0xFFFFu) * da_snow_cap() / 65535.f;
        }
        Msg("* [qa] window %.2f %.2f: top %.2f base %.2f taper %.2f shelter %.2f opened %.2f fine depth %.3f", x, z, top, b[0],
            b[1], b[2], b[3], fine);
    }
}
} // namespace

void da_ground_window_probe(pcstr args)
{
    SProbeReq r{0.f, 0.f, 0.25f, 0.f, 8};
    if (args)
        scan(args, r.x, r.z, r.dx, r.dz, r.count);
    r.count = clampr(r.count, 1, 64);
    g_probe_req = r;
    g_probe_pending = true;
}

void da_ground_frame_prepare(CBackend& cmd_list)
{
    if (g_probe_pending)
        window_probe();
    g.voxel = {};
    da_voxel_maps(g.voxel);
    if (!(g.tris || g.voxel.heights) || !ensure_shaders())
        return;
    // The snow is the window's only reader: nothing is rasterised while it has nothing to draw, and the
    // first snowy frame rebuilds the whole window before the snow reads it.
    if (!da_snow_depth_active())
    {
        g.valid = false;
        return;
    }
    if ((g_snow_ground->side[g.preset] != g.n || g_snow_ground->texel[g.preset] != g.texel || !g.base.live()) && !window_create())
        return;
    // A new terrain upload (a bake): every texel's cover test changes.
    Fvector4 level_xf, level_y;
    const u32 terrain = da_snow_level_terrain(level_xf, level_y);
    if (terrain != g.terrain_version)
    {
        g.terrain_version = terrain;
        g.valid = false;
    }

    const Fvector& cam = Device.vCameraPosition;
    const int half = int(g.n) / 2;
    const int nx = floor_div(int(std::floor(cam.x / g.texel)) - half, k_step) * k_step;
    const int nz = floor_div(int(std::floor(cam.z / g.texel)) - half, k_step) * k_step;
    Rect strips[3];
    u32 count = window_strips(g.org_x, g.org_z, nx, nz, int(g.n), g.valid, strips);
    const Rect window{nx, nz, nx + int(g.n), nz + int(g.n)};
    // What was dug of the terrain, a column's slope round it.
    if (Fbox box; da_voxel_changed(g.voxel_serial, box) && g.valid)
    {
        const auto texel = [](float x, float round) { return int(std::floor(x / g.texel + round)); };
        const float edge = g.voxel.voxel;
        const Rect r{std::max(texel(box.vMin.x - edge, 0.f), window.x0), std::max(texel(box.vMin.z - edge, 0.f), window.z0),
            std::min(texel(box.vMax.x + edge, 1.f), window.x1), std::min(texel(box.vMax.z + edge, 1.f), window.z1)};
        if (r.x0 < r.x1 && r.z0 < r.z1)
            strips[count++] = r;
    }
    if (!count)
        return;
    g.org_x = nx;
    g.org_z = nz;
    g.valid = true;

    GPU_MARK_CTX(cmd_list, DA_ground_window);
    for (u32 i = 0; i < count; ++i)
    {
        clear_rect(cmd_list, g.raw_solid, strips[i]);
        clear_rect(cmd_list, g.raw_water, strips[i]);
        clear_rect(cmd_list, g.raw_low, strips[i]);
        raster_rect(cmd_list, strips[i]);
        voxel_rect(cmd_list, strips[i]);
    }
    for (u32 i = 0; i < count; ++i)
        resolve_rect(cmd_list, strips[i], window);
}

DaGroundShells* da_ground_shells_build(const SSnowField& f)
{
    DaGroundShells* out = xr_new<DaGroundShells>();
    std::shared_lock lock(g_cpu_readers);
    shells_build(f, *out);
    return out;
}

void da_ground_shells_upload(DaGroundShells* shells)
{
    if (!shells || shells->verts.empty() || shells->indices.empty())
        return;
    gvk::BufferDesc desc{};
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.ByteWidth = u32(shells->verts.size() * sizeof(ShellVert));
    desc.BindFlags = gvk::BIND_VERTEX_BUFFER;
    const gvk::SubresourceData vdata{shells->verts.data(), 0, 0};
    gvk::BufferDesc idesc = desc;
    idesc.ByteWidth = u32(shells->indices.size() * sizeof(u16));
    idesc.BindFlags = gvk::BIND_INDEX_BUFFER;
    const gvk::SubresourceData idata{shells->indices.data(), 0, 0};
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, &vdata, &shells->vb)) ||
        gvk::Failed(HW.pDevice->CreateBuffer(&idesc, &idata, &shells->ib)))
    {
        Msg("! [ground] the snow shells (%u vertices) could not be uploaded", u32(shells->verts.size()));
        release(shells->vb);
        release(shells->ib);
        shells->chunks.clear();
    }
    xr_release(shells->verts, shells->indices);
}

void da_ground_shells_adopt(DaGroundShells* shells)
{
    shells_release();
    if (!shells)
        return;
    g.shell_vb = shells->vb;
    g.shell_ib = shells->ib;
    g.shell_chunks = std::move(shells->chunks);
    if (g.shell_vb && g.shell_ib)
    {
        static const VertexElement decl[] = {
            {0, 0, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
            {0, 16, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
            gvk::DECL_END()};
        g.shell_geom.create(decl, g.shell_vb, g.shell_ib);
    }
    else
        g.shell_chunks.clear();
    xr_delete(shells);
}

void da_ground_shells_discard(DaGroundShells* shells)
{
    if (!shells)
        return;
    release(shells->vb);
    release(shells->ib);
    xr_delete(shells);
}

void da_ground_snow_release()
{
    shells_release();
    window_placeholders();
}

u32 da_ground_shells_render(CBackend& cmd_list, float reach)
{
    if (!g.shell_geom || g.shell_chunks.empty())
        return 0;
    const Fvector& cam = Device.vCameraPosition;
    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    cmd_list.set_Geometry(g.shell_geom);
    u32 drawn = 0;
    for (const Ground::ShellChunk& c : g.shell_chunks)
    {
        // the roof's snow raises a chunk
        Fbox box = c.box;
        box.vMax.y += g_snow_roofs->snow_height;
        const float dx = std::max(std::max(box.vMin.x - cam.x, cam.x - box.vMax.x), 0.f);
        const float dz = std::max(std::max(box.vMin.z - cam.z, cam.z - box.vMax.z), 0.f);
        if (dx * dx + dz * dz > reach * reach)
            continue;
        u32 mask = FRUSTUM_P_LRTB | FRUSTUM_P_FAR;
        if (frustum.testAABB(&box.vMin.x, mask) == fcvNone)
            continue;
        cmd_list.Render(gvk::PT_TRIANGLELIST, c.base_vertex, 0, c.vcount, c.first_index, c.tris);
        ++drawn;
    }
    return drawn;
}

bool da_ground_cdb(DaGroundCdb& out)
{
    if (!g.tris)
        return false;
    out.verts = g.verts_srv;
    out.tris = g.tris_srv;
    out.tri_count = g.tri_count;
    out.bounds = g.bounds;
    return true;
}

Fvector4 da_ground_top_xf()
{
    const float w = g.n ? 1.f / (float(g.n) * g.texel) : 0.f;
    return {w, w, 0.f, 0.f};
}

bool da_ground_window(Fvector4& win, Fvector4& win2)
{
    if (!g.valid || !g.n)
    {
        win.set(0.f, 0.f, 0.f, g_snow_ground->blend);
        win2.set(1.f, 1.f, 0.f, 0.f);
        return false;
    }
    const float half = float(g.n) * 0.5f;
    win.set((float(g.org_x) + half) * g.texel, (float(g.org_z) + half) * g.texel, (half - float(k_edge)) * g.texel,
        g_snow_ground->blend);
    win2.set(float(g.n), 1.f / g.texel, 0.f, 0.f);
    return true;
}

void da_ground_apply_preset(u32 preset) { g.preset = std::min(preset, k_presets - 1); }

void da_ground_destroy()
{
    {
        std::unique_lock lock(g_cpu_readers);
        release_cdb();
    }
    shells_release();
    g.raw_solid.destroy();
    g.raw_water.destroy();
    g.raw_low.destroy();
    g.top.destroy();
    g.base.destroy();
    g.shore.destroy();
    g.n = 0;
    g.texel = 0.f;
    g.valid = false;
    g.clear.destroy();
    g.raster.destroy();
    g.resolve.destroy();
    g.terrain.destroy();
    g.shaders_tried = false;
    g.shaders_ok = false;
}
} // namespace xray::render
