// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "VoxelTerrain.h"

#include "IGame_Level.h"
#include "VoxelTerrainEdits.h"
#include "xrCDB/xr_area.h"
#include "xrCore/XMS/xms_core.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
constexpr pcstr kFile = "level.voxels";
// The collision's indices: the level's own triangles and vertices keep the numbers below.
constexpr u32 kStaticRoom = 1u << 24;
constexpr u64 kCollisionBudget = 48ull << 20;
constexpr size_t kChangesKept = 64;

Fbox box_of(const vox_box& b)
{
    Fbox box;
    if (b.lo[0] > b.hi[0])
        box.invalidate();
    else
        box.set(b.lo[0], b.lo[1], b.lo[2], b.hi[0], b.hi[1], b.hi[2]);
    return box;
}
} // namespace

CVoxelTerrain::~CVoxelTerrain() { Unload(); }

void CVoxelTerrain::Load(pcstr level, CObjectSpace& space)
{
    ZoneScoped;

    VERIFY(!m_field);
    IReader* file = FS.r_open("$level$", kFile);
    if (!file)
        return;
    // The ground of a level is whoever's the level is: a file laid into a level of the game, or of another module, would
    // bury it.
    if (const XMS::Module* owner = XMS::FileOwner("$level$", kFile); owner != XMS::FileOwner("$level$", "level"))
    {
        Msg("! [voxel terrain] %s of the module [%s] is left out: the level is not its own", kFile, owner ? owner->id.c_str() : "");
        FS.r_close(file);
        return;
    }
    CTimer timer;
    timer.Start();
    m_field = vox_load(file->pointer(), file->length());
    FS.r_close(file);
    R_ASSERT3(m_field, "The voxel terrain of the level could not be read", vox_error());
    vox_retain(m_field);
    m_built = m_field;
    vox_box laid;
    m_field = LayModuleEdits(level, m_field, laid);
    m_laid = box_of(laid);

    vox_retain(m_field);
    m_base = m_field;
    vox_get_desc(m_field, &m_desc);
    m_box.set(m_desc.origin[0], m_desc.origin[1], m_desc.origin[2], m_desc.origin[0] + float(m_desc.size[0]) * m_desc.voxel,
        m_desc.origin[1] + float(m_desc.height) * m_desc.voxel, m_desc.origin[2] + float(m_desc.size[1]) * m_desc.voxel);

    vox_collider_desc desc{};
    desc.first_triangle = desc.first_vertex = kStaticRoom;
    desc.budget = kCollisionBudget;
    const u16 fallback = GMLib.GetMaterialIdx("default");
    for (u32 i = 0; i < vox_material_count(m_field); ++i)
    {
        vox_material m;
        vox_get_material(m_field, i, &m);
        u16 game = m.game_material && m.game_material[0] ? GMLib.GetMaterialIdx(m.game_material) : fallback;
        if (game == GAMEMTL_NONE_IDX)
        {
            Msg("! [voxel terrain] material [%s]: the game has no material [%s], [default] takes its place", m.name, m.game_material);
            game = fallback;
        }
        m_materials.push_back({m.name, m.texture, game, m.tile, u8(m.under), u8(m.steep), m.flags});
        CDB::TRI tri{};
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(game);
        tri.material = game;
        tri.suppress_shadows = mtl && mtl->Flags.is(SGameMtl::flSuppressShadows);
        tri.suppress_wm = mtl && mtl->Flags.is(SGameMtl::flSuppressWallmarks);
        desc.dummies[i] = tri.dummy;
    }
    m_collider = vox_collider_create(&desc);
    R_ASSERT2(m_collider, "The voxel terrain's collision has no addresses");
    vox_collider_set(m_collider, m_field, nullptr);
    m_space = &space;
    space.AttachTerrain(m_collider, m_box);
    m_serial = 1;

    vox_stats stats;
    vox_get_stats(m_field, &stats);
    Msg("* [voxel terrain] %.0f x %.0f m at %.2f m, %u material(s), %.1f MB, read in %.0f ms", m_box.vMax.x - m_box.vMin.x,
        m_box.vMax.z - m_box.vMin.z, m_desc.voxel, u32(m_materials.size()), float(stats.bytes) / 1048576.f,
        timer.GetElapsed_sec() * 1000.f);
    if (!GEnv.isDedicatedServer && GEnv.Render->GetBackendAPI() != IRender::BackendAPI::Vulkan)
        Msg("! [voxel terrain] only the Vulkan renderer draws it: the ground of this level stays unseen with the one in use");
}

void CVoxelTerrain::Unload()
{
    if (!m_field)
        return;
    m_space->AttachTerrain(nullptr, m_box);
    vox_collider_destroy(m_collider);
    vox_release(m_field);
    vox_release(m_base);
    vox_release(m_built);
    m_collider = nullptr;
    m_field = nullptr;
    m_base = nullptr;
    m_built = nullptr;
    m_space = nullptr;
    m_materials.clear();
    m_changes.clear();
    m_laid.invalidate();
    m_serial = 0;
    m_edited = false;
}

const vox_field* CVoxelTerrain::Acquire() const
{
    ScopeLock lock(&m_lock);
    if (m_field)
        vox_retain(m_field);
    return m_field;
}

bool CVoxelTerrain::Inside(float x, float z) const
{
    return m_field && x >= m_box.vMin.x && x <= m_box.vMax.x && z >= m_box.vMin.z && z <= m_box.vMax.z;
}

const CVoxelTerrain::Material* CVoxelTerrain::TopMaterial(float x, float z) const
{
    if (!Inside(x, z))
        return nullptr;
    const auto column = [this](float at, u32 axis) {
        return std::min(u32(std::max((at - m_desc.origin[axis * 2]) / m_desc.voxel + 0.5f, 0.f)), m_desc.size[axis] - 1);
    };
    u16 height;
    u8 material;
    vox_read_top(m_field, column(x, 0), column(z, 1), 1, 1, &height, &material);
    return &m_materials[std::min(size_t(material), m_materials.size() - 1)];
}

bool CVoxelTerrain::Height(float x, float z, float& height) const
{
    if (!Inside(x, z))
        return false;
    height = vox_height_at(m_field, x, z);
    return true;
}

Fbox CVoxelTerrain::ChangedSince(u32 serial) const
{
    Fbox box;
    box.invalidate();
    if (serial == m_serial)
        return box;
    if (m_changes.empty() || m_changes.front().serial > serial + 1)
        return m_box;
    for (const Change& c : m_changes)
        if (c.serial > serial)
            box.merge(c.box);
    return box;
}

void CVoxelTerrain::Adopt(vox_field* field, const vox_box& box)
{
    const vox_field* old = m_field;
    {
        ScopeLock lock(&m_lock);
        m_field = field;
    }
    vox_release(old);
    vox_collider_set(m_collider, m_field, &box);
    if (m_changes.size() == kChangesKept)
        m_changes.pop_front();
    m_changes.push_back({++m_serial, box_of(box)});
    m_edited = true;
    g_pGameLevel->OnTerrainChanged(m_changes.back().box);
}

bool CVoxelTerrain::Edit(const vox_op* ops, u32 count, vox_edit_info* info)
{
    if (!m_field)
        return false;
    vox_edit_info own;
    if (!info)
        info = &own;
    xr_vector<vox_op> runtime(ops, ops + count);
    for (vox_op& op : runtime)
        op.flags |= VOX_OP_RUNTIME;
    vox_field* field = vox_edit(m_field, runtime.data(), count, info);
    if (!field)
    {
        Msg("! [voxel terrain] an edit was refused: %s", vox_error());
        return false;
    }
    if (field == m_field)
    {
        vox_release(field);
        return false;
    }
    Adopt(field, info->box);
    return true;
}

bool CVoxelTerrain::WriteEdits(const vox_field* field, xr_vector<u8>& out)
{
    return vox_save_edits(
               field,
               [](void* ctx, const void* data, uint64_t size) {
                   auto& to = *static_cast<xr_vector<u8>*>(ctx);
                   to.insert(to.end(), static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
               },
               &out) != 0;
}

bool CVoxelTerrain::ReadEdits(const void* data, size_t size)
{
    if (!m_field)
        return false;
    vox_box box;
    vox_field* field = size ? vox_load_edits(m_base, data, size, &box) : nullptr;
    if (size && !field)
        Msg("! [voxel terrain] the save's edits of the ground are left out: %s", vox_error());
    const bool read = field || !size;
    if (!field)
    {
        if (!m_edited)
            return read;
        box = {{flt_max, flt_max, flt_max}, {-flt_max, -flt_max, -flt_max}};
        field = const_cast<vox_field*>(m_base);
        vox_retain(field);
    }
    // where the game had changed the ground it is the level's own again
    const float side = float(VOX_TILE) * m_desc.voxel;
    for (u32 z = 0; m_edited && z < m_desc.size[1] / VOX_TILE; ++z)
        for (u32 x = 0; x < m_desc.size[0] / VOX_TILE; ++x)
            if (vox_tile_edited(m_field, x, z))
            {
                const float lo[3]{m_desc.origin[0] + float(x) * side, m_box.vMin.y, m_desc.origin[2] + float(z) * side};
                const float hi[3]{lo[0] + side, m_box.vMax.y, lo[2] + side};
                for (u32 i = 0; i < 3; ++i)
                {
                    box.lo[i] = std::min(box.lo[i], lo[i]);
                    box.hi[i] = std::max(box.hi[i], hi[i]);
                }
            }
    Adopt(field, box);
    m_edited = field != m_base;
    return read;
}

void CVoxelTerrain::OnFrame()
{
    if (m_collider)
        vox_collider_tick(m_collider);
}
