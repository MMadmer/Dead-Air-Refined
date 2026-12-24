// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "VisualCheck.h"

#include "DetailFormat.h"
#include "DetailModel.h"
#include "FLOD.h"

#include <algorithm>
#include <memory>

namespace xray::render
{
namespace
{
using VisualPart = std::unique_ptr<IReader, decltype([](IReader* part) { part->close(); })>;

// A file nests its parts as deep as it likes, and every level is a call.
constexpr u32 deepest_visual_part = 8;

struct VisualMesh
{
    u32 vertices{}, indices{};
};

template <typename... Args>
bool unsound(xr_string& why, pcstr format, Args... args)
{
    string256 text;
    xr_sprintf(text, format, args...);
    why = text;
    return false;
}

bool sound_mesh(IReader& chunk, const VisualTables::Geometry& tables, pcstr kind, VisualMesh& mesh, xr_string& why)
{
    if (chunk.elapsed() < 24)
        return unsound(why, "has a %sgeometry record that is cut short", kind);
    const u32 vb = chunk.r_u32(), vbase = chunk.r_u32(), vcount = chunk.r_u32();
    const u32 ib = chunk.r_u32(), ibase = chunk.r_u32(), icount = chunk.r_u32();
    if (vb >= tables.vertices.size() || u64(vbase) + vcount > tables.vertices[vb] || ib >= tables.indices.size() ||
        u64(ibase) + icount > tables.indices[ib])
        return unsound(why, "has %sgeometry outside the buffers", kind);
    mesh = {vcount, icount};
    return true;
}

// The renderer draws a window without looking at it again.
bool sound_window(const FSlideWindow& window, const VisualMesh& mesh)
{
    return u64(window.offset) + u64(window.num_tris) * 3 <= mesh.indices && window.num_verts <= mesh.vertices;
}

// The windows a progressive visual carries itself: sixteen reserved bytes, the count, the windows.
bool sound_windows(IReader& visual, const VisualMesh& mesh)
{
    const size_t size = visual.find_chunk(OGF_SWIDATA);
    if (size < 20 || size_t(visual.elapsed()) < size)
        return false;
    visual.advance(16);
    const u32 count = visual.r_u32();
    if (!count || count > (size - 20) / sizeof(FSlideWindow))
        return false;
    for (u32 i = 0; i < count; ++i)
    {
        FSlideWindow window;
        visual.r(&window, sizeof(window));
        if (!sound_window(window, mesh))
            return false;
    }
    return true;
}

bool sound_children(IReader& visual, size_t size, u32 visuals, xr_string& why)
{
    const u32 count = size >= 4 ? visual.r_u32() : u32(-1);
    if (count == u32(-1) || size_t(count) * 4 + 4 > size)
        return unsound(why, "has a list of children that is cut short");
    for (u32 i = 0; i < count; ++i)
    {
        if (const u32 child = visual.r_u32(); child >= visuals)
            return unsound(why, "names the child %u of %u", child, visuals);
    }
    return true;
}

// `depth`: how many visuals of the file this one lies in; none for a visual of a level's table.
bool sound_static_visual(IReader& visual, const VisualTables& tables, std::optional<u32> depth, xr_string& why)
{
    ogf_header header;
    if (visual.find_chunk(OGF_HEADER) != sizeof(header))
        return unsound(why, "has no header");
    visual.r(&header, sizeof(header));

    const bool tree = header.type == MT_TREE_ST || header.type == MT_TREE_PM;
    const bool drawn = tree || header.type == MT_NORMAL || header.type == MT_PROGRESSIVE;
    const bool parent = header.type == MT_HIERRARHY || header.type == MT_LOD;
    if (header.format_version != xrOGF_FormatVersion || (!drawn && !parent))
        return unsound(why, "is of type %u (format %u): not a static visual", header.type, header.format_version);
    // The names of a visual's own shader and texture stand before the number.
    if (header.shader_id >= tables.shaders && header.shader_id && !visual.find_chunk(OGF_TEXTURE))
        return unsound(why, "names shader %u of %u", header.shader_id, tables.shaders);
    if (visual.find_chunk(OGF_VCONTAINER) || visual.find_chunk(OGF_ICONTAINER))
        return unsound(why, "carries a container a static visual does not");

    VisualMesh mesh;
    const bool geometry = visual.find_chunk(OGF_GCONTAINER);
    if (geometry && !sound_mesh(visual, tables.geometry, "", mesh, why))
        return false;
    // Vertices of its own are counted against their chunk as they are read.
    const bool own = depth && !tree && visual.find_chunk(OGF_VERTICES) && visual.find_chunk(OGF_INDICES);
    if (drawn && !geometry && !own)
        return unsound(why, "has no geometry");
    // Its matrix and the two scales of its colours.
    if (tree && visual.find_chunk(OGF_TREEDEF2) < sizeof(Fmatrix) + 2 * (sizeof(Fvector) + 2 * sizeof(float)))
        return unsound(why, "is a tree without its definition");
    if (header.type == MT_PROGRESSIVE && geometry && !sound_windows(visual, mesh))
        return unsound(why, "is progressive without its windows, or with windows outside it");
    // Eight faces of four vertices each.
    if (header.type == MT_LOD && visual.find_chunk(OGF_LODDEF2) < 8 * sizeof(FLOD::_face::v))
        return unsound(why, "is a LOD without its definition");

    // Fast geometry is read beside the other one, and from a file only where the level has some.
    if ((!depth || (geometry && tables.fast)) && visual.find_chunk(OGF_FASTPATH))
    {
        const VisualPart path(visual.open_chunk(OGF_FASTPATH));
        const VisualPart record(path ? path->open_chunk(OGF_GCONTAINER) : nullptr);
        if (!record || !tables.fast)
            return unsound(why, "has fast geometry, and there are no buffers for it");
        VisualMesh fast;
        if (!sound_mesh(*record, *tables.fast, "fast ", fast, why))
            return false;
        if (header.type == MT_PROGRESSIVE && !sound_windows(*path, fast))
            return unsound(why, "has fast geometry without its windows, or with windows outside it");
    }
    if (header.type == MT_TREE_PM)
    {
        const u32 id = visual.find_chunk(OGF_SWICONTAINER) >= 4 ? visual.r_u32() : u32(-1);
        if (id >= tables.windows.size())
            return unsound(why, "names sliding windows that are not there");
        const FSlideWindowItem& item = tables.windows[id];
        const std::span<const FSlideWindow> windows(item.sw, item.sw ? item.count : 0);
        if (windows.empty() || !std::ranges::all_of(windows, [&](const auto& window) { return sound_window(window, mesh); }))
            return unsound(why, "has sliding windows outside its geometry");
    }

    // A hierarchy and a LOD are their children: without them their loader stops the game.
    if (const size_t size = visual.find_chunk(OGF_CHILDREN_L))
        return sound_children(visual, size, tables.visuals, why);
    const VisualPart parts(visual.open_chunk(OGF_CHILDREN));
    if (!parts)
        return !parent || unsound(why, "is a hierarchy without its children");
    if (!depth || *depth == deepest_visual_part)
        return unsound(why, "carries parts a static visual does not");
    for (u32 i = 0;; ++i)
    {
        const VisualPart part(parts->open_chunk(i));
        if (!part)
            return true;
        if (!sound_static_visual(*part, tables, *depth + 1, why))
            return unsound(why, "has a part %u that %s", i, why.c_str());
    }
}

bool sound_detail(IReader& model)
{
    model.skip_stringZ(); // the shader
    model.skip_stringZ(); // the texture
    if (model.elapsed() < 20)
        return false;
    model.advance(12); // the flags, the least and the largest scale
    const u32 vertices = model.r_u32(), indices = model.r_u32();
    return vertices && indices % 3 == 0 &&
        u64(vertices) * sizeof(CDetail::fvfVertexIn) + u64(indices) * sizeof(u16) <= u64(model.elapsed());
}
} // namespace

bool sound_visual(IReader& visual, const VisualTables& tables, xr_string& why)
{
    return sound_static_visual(visual, tables, {}, why);
}

bool sound_visual_file(IReader& visual, const VisualTables& tables, xr_string& why)
{
    return sound_static_visual(visual, tables, 0u, why);
}

bool sound_details(IReader& details, u32 most, xr_string& why)
{
    DetailHeader header;
    if (details.find_chunk(0) < sizeof(header))
        return unsound(why, "has no header");
    details.r(&header, sizeof(header));
    if (header.version() != DETAIL_VERSION)
        return unsound(why, "is of version %u, the game reads %u", header.version(), DETAIL_VERSION);
    if (!header.object_count() || header.object_count() > most)
        return unsound(why, "has %u models, a level has from 1 to %u", header.object_count(), most);

    const VisualPart models(details.open_chunk(1));
    for (u32 id = 0; id < header.object_count(); ++id)
    {
        const VisualPart model(models ? models->open_chunk(id) : nullptr);
        if (!model || !sound_detail(*model))
            return unsound(why, "has no model %u of %u, or a broken one", id, header.object_count());
    }

    const VisualPart slots(details.open_chunk(2));
    const u64 there = slots ? slots->length() / sizeof(DetailSlot) : 0;
    const u64 places = u64(header.x_size()) * header.z_size();
    if (!places || there < places)
        return unsound(why, "has %llu slots for a grid of %u by %u", there, header.x_size(), header.z_size());
    return true;
}
} // namespace xray::render
