// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "VoxelTerrainEdits.h"

#include "xrCore/Tuning.h"
#include "xrXms/xms_level_edits.h"

namespace
{
using XMS::LuaValue;

constexpr int kVersion = 1; // of overlay.voxels

// What an edit or a material does not say of itself.
struct VoxelEdits
{
    float noise_scale, tile, least_tile;

    void Read(const Tuning::Section& in)
    {
        in(noise_scale, "noise_scale");
        in(tile, "tile");
        in(least_tile, "least_tile", EPS);
    }
};
const Tuning::Table<VoxelEdits> g_voxel_edits{"engine_voxel_edits"};

constexpr struct
{
    pcstr name;
    u32 kind;
    pcstr keys; // beside the place's: " amount "
} kOps[] = {
    {"raise", VOX_RAISE, " amount material "},
    {"flatten", VOX_LEVEL, " height strength material "},
    {"smooth", VOX_SMOOTH, " strength "},
    {"noise", VOX_NOISE, " amount scale seed material "},
    {"ramp", VOX_RAMP, " strength material "},
    {"paint", VOX_PAINT, " material strength seed "},
    {"dig", VOX_DIG, ""},
    {"fill", VOX_FILL, " material "},
    {"coat", VOX_COAT, " material "},
    {"soften", VOX_SOFTEN, " strength "},
};

bool listed(pcstr keys, const xr_string& key)
{
    const xr_string word = " " + key + " ";
    return strstr(keys, word.c_str()) != nullptr;
}

// `count` numbers, or `count + 1` with the height in the middle where two are asked for.
bool numbers(const LuaValue& v, u32 count, float* out)
{
    if (v.type != LuaValue::Table || (v.arr.size() != count && !(count == 2 && v.arr.size() == 3)))
        return false;
    for (u32 i = 0, k = 0; i < v.arr.size(); ++i)
    {
        if (v.arr[i].type != LuaValue::Number || !_valid(float(v.arr[i].n)))
            return false;
        if (count == 2 && v.arr.size() == 3 && i == 1)
            continue;
        out[k++] = float(v.arr[i].n);
    }
    return true;
}

u32 material_of(const vox_field* field, const xr_string& name)
{
    vox_material m;
    for (u32 i = 0; i < vox_material_count(field); ++i)
    {
        vox_get_material(field, i, &m);
        if (name == m.name)
            return i;
    }
    return VOX_NO_MATERIAL;
}
} // namespace

bool CVoxelTerrainEdits::Add(const LuaValue& edit, const vox_field* field, xr_string& why)
{
    const xr_string name = edit.type == LuaValue::Table ? edit.text("op") : xr_string();
    const auto known = std::find_if(std::begin(kOps), std::end(kOps), [&](const auto& o) { return name == o.name; });
    if (known == std::end(kOps))
    {
        why = "has the unknown op '" + name + "'";
        return false;
    }
    const auto refuse = [&](const xr_string& what) {
        why = "(" + name + ") " + what;
        return false;
    };
    for (const xr_string& key : edit.keys)
        if (!listed(" op at path radius size heading falloff ", key) && !listed(known->keys, key))
            return refuse("takes no key '" + key + "'");

    vox_op op{};
    op.kind = known->kind;
    op.material = VOX_NO_MATERIAL;
    const bool body = op.kind >= VOX_DIG;
    const u32 axes = body || op.kind == VOX_RAMP ? 3 : 2;
    const auto number = [&](pcstr key, float other) {
        const LuaValue* v = edit.get(key);
        if (!v)
            return other;
        if (v->type != LuaValue::Number || !_valid(float(v->n)))
            why = key;
        return float(v->n);
    };
    why.clear();
    const float radius = number("radius", -1.f), falloff = number("falloff", 0.f);
    op.value = number("amount", number("height", 0.f));
    op.strength = number("strength", 1.f);
    op.wave = number("scale", g_voxel_edits->noise_scale);
    op.seed = u32(number("seed", 0.f));
    op.heading = deg2rad(number("heading", 0.f));
    if (!why.empty())
        return refuse(why + " takes a number");
    if (falloff < 0.f)
        return refuse("falloff is below 0");
    for (const auto& [needs, key] : {std::pair{op.kind == VOX_RAISE || op.kind == VOX_NOISE, "amount"},
             {op.kind == VOX_LEVEL, "height"}, {op.kind == VOX_PAINT || op.kind == VOX_COAT, "material"}})
        if (needs && !edit.get(key))
            return refuse(xr_string("takes ") + key);
    if (const xr_string material = edit.text("material"); !material.empty())
    {
        op.material = material_of(field, material);
        if (op.material == VOX_NO_MATERIAL)
            return refuse("material: the terrain has no '" + material + "'");
    }

    // The fall-off lies outside of what a surface edit does whole; the core counts it into the size.
    const float grow = body ? 0.f : falloff;
    op.edge = falloff;
    const LuaValue *at = edit.get("at"), *path = edit.get("path"), *size = edit.get("size");
    vox_desc desc;
    vox_get_desc(field, &desc);
    float p[3]{};
    const auto place = [&](const float (&from)[3]) {
        op.a[0] = from[0];
        op.a[1] = axes == 3 ? from[1] : desc.origin[1];
        op.a[2] = axes == 3 ? from[2] : from[1];
        std::copy(std::begin(op.a), std::end(op.a), op.b);
    };
    if (path)
    {
        if (at || size)
            return refuse("takes a path, or a place: not both");
        if (path->type != LuaValue::Table || path->arr.empty() || path->arr.size() > VOX_MAX_PATH)
            return refuse("path takes a list of points");
        if (!(radius >= 0.f))
            return refuse("takes radius");
        xr_vector<float> points;
        points.reserve(path->arr.size() * 3);
        for (const LuaValue& point : path->arr)
        {
            if (!numbers(point, axes, p))
                return refuse(axes == 3 ? "path: a point takes { x, y, z } in metres" : "path: a point takes { x, z } in metres");
            place(p);
            points.insert(points.end(), std::begin(op.a), std::end(op.a));
        }
        op.shape = VOX_PATH;
        op.size[0] = radius + grow;
        op.data = points.data();
        op.data_size[0] = u32(path->arr.size());
        op.data_size[1] = 3;
        m_paths.push_back(std::move(points));
    }
    else if (op.kind == VOX_RAMP)
        return refuse("takes a path of { x, y, z }");
    else if (at)
    {
        if (!numbers(*at, axes, p))
            return refuse(axes == 3 ? "at takes { x, y, z } in metres" : "at takes { x, z } in metres");
        place(p);
        if (size)
        {
            float s[3]{};
            if (!numbers(*size, axes, s))
                return refuse(axes == 3 ? "size takes { x, y, z } in metres" : "size takes { x, z } in metres");
            op.shape = VOX_RECT;
            op.size[0] = s[0] * 0.5f + grow;
            op.size[1] = s[1] * 0.5f;
            op.size[2] = s[axes - 1] * 0.5f + grow;
        }
        else if (radius >= 0.f)
            op.size[0] = radius + grow;
        else
            return refuse("takes radius, or size");
    }
    else if (body || size || radius >= 0.f)
        return refuse("takes at, or a path");
    else
    {
        // All of the terrain.
        op.shape = VOX_RECT;
        for (const u32 axis : {0u, 2u})
        {
            const float half = float(desc.size[axis / 2]) * desc.voxel * 0.5f;
            op.a[axis] = op.b[axis] = desc.origin[axis] + half;
            op.size[axis] = half + falloff + 1.f;
        }
    }
    ops.push_back(op);
    return true;
}

namespace
{
// The palette with the materials of a module's text after its own; a name it has stays what it is.
vox_field* with_materials(vox_field* field, const LuaValue& list, pcstr path)
{
    xr_vector<vox_material> all(vox_material_count(field));
    for (u32 i = 0; i < all.size(); ++i)
        vox_get_material(field, i, &all[i]);
    const size_t own = all.size();
    xr_vector<const LuaValue*> added;
    for (const LuaValue& m : list.arr)
    {
        const LuaValue* name = m.get("name");
        if (!name || name->type != LuaValue::String || name->s.empty())
            Msg("! [voxel terrain] %s: a material without a name is left out", path);
        else if (std::none_of(all.begin(), all.end(), [&](const vox_material& o) { return name->s == o.name; }))
        {
            if (all.size() == VOX_MAX_MATERIALS)
            {
                Msg("! [voxel terrain] %s: the terrain has %u materials already, [%s] is left out", path, VOX_MAX_MATERIALS, name->s.c_str());
                continue;
            }
            const LuaValue *texture = m.get("texture"), *material = m.get("material");
            const u32 self = u32(all.size());
            all.push_back({name->s.c_str(), texture && texture->type == LuaValue::String ? texture->s.c_str() : "",
                material && material->type == LuaValue::String ? material->s.c_str() : "",
                std::max(float(m.number("tile", g_voxel_edits->tile)), g_voxel_edits->least_tile), self, self,
                (m.flag("grass", false) ? VOX_MATERIAL_GRASS : 0u) | (m.flag("fixed", false) ? VOX_MATERIAL_FIXED : 0u)});
            added.push_back(&m);
        }
    }
    if (added.empty())
        return field;
    for (size_t i = 0; i < added.size(); ++i)
        for (const auto& [key, index] : {std::pair{"under", &all[own + i].under}, {"steep", &all[own + i].steep}})
            if (const LuaValue* name = added[i]->get(key); name && name->type == LuaValue::String)
            {
                const auto it = std::find_if(all.begin(), all.end(), [&](const vox_material& o) { return name->s == o.name; });
                if (it == all.end())
                    Msg("! [voxel terrain] %s: material [%s]: the terrain has no [%s] for its %s", path, all[own + i].name, name->s.c_str(), key);
                else
                    *index = u32(it - all.begin());
            }
    vox_field* out = vox_with_materials(field, all.data(), u32(all.size()));
    if (!out)
    {
        Msg("! [voxel terrain] %s: its materials are left out: %s", path, vox_error());
        return field;
    }
    vox_release(field);
    return out;
}

void merge(vox_box& box, const vox_box& with)
{
    if (with.lo[0] > with.hi[0])
        return;
    if (box.lo[0] > box.hi[0])
    {
        box = with;
        return;
    }
    for (u32 i = 0; i < 3; ++i)
    {
        box.lo[i] = std::min(box.lo[i], with.lo[i]);
        box.hi[i] = std::max(box.hi[i], with.hi[i]);
    }
}
} // namespace

vox_field* LayModuleEdits(pcstr level, vox_field* field, vox_box& box)
{
    box = {{1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}};
    u32 laid = 0;
    XMS::ForEachLevelText(level, "overlay.voxels", [&](pcstr path, const char* text, size_t size) {
        LuaValue root;
        xr_string why;
        if (!XMS::ReadLuaData(text, size, root, why) || !XMS::UpgradeLuaData(root, "voxels", kVersion, nullptr, true, why))
        {
            Msg("! [voxel terrain] %s: %s, refused", path, why.c_str());
            return;
        }
        if (const LuaValue* materials = root.get("materials"))
            field = with_materials(field, *materials, path);
        CVoxelTerrainEdits edits;
        if (const LuaValue* list = root.get("edits"))
            for (size_t i = 0; i < list->arr.size(); ++i)
                if (!edits.Add(list->arr[i], field, why))
                    Msg("! [voxel terrain] %s: edit %u %s, left out", path, u32(i + 1), why.c_str());
        if (edits.ops.empty())
            return;
        vox_edit_info info;
        vox_field* next = vox_edit(field, edits.ops.data(), u32(edits.ops.size()), &info);
        if (!next)
        {
            Msg("! [voxel terrain] %s: %s, refused", path, vox_error());
            return;
        }
        vox_release(field);
        field = next;
        merge(box, info.box);
        laid += u32(edits.ops.size());
        Msg("* [voxel terrain] %s: %u edit(s) laid over the level's ground", path, u32(edits.ops.size()));
    });
    if (laid)
        if (vox_field* base = vox_as_base(field))
        {
            vox_release(field);
            field = base;
        }
    return field;
}
