// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain of the level that is played (docs/dead-air/VOXEL_TERRAIN.md): the field of its level.voxels, the
// collision beside the static model, the edits of the running game and who has seen them. The core (xrVoxel) holds the
// data; the renderer, the AI map, the grass and the scripts read it through here.
#pragma once

#include "IGame_Level.h"

#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_fbox.h"
#include "xrCore/xrstring.h"
#include "xrVoxel/xrVoxel.h"

class CVoxelTerrain final : public IVoxelTerrain,
                            Noncopyable
{
public:
    struct Material
    {
        shared_str name, texture;
        u16 game_material; // the index in the game's library
        float tile;        // metres one repeat of the texture covers
        u8 under, steep;
        u32 flags; // VOX_MATERIAL_*
    };

    ~CVoxelTerrain() override;

    void Load(pcstr level, CObjectSpace& space) override;
    void Unload();

    [[nodiscard]] bool Exists() const { return m_field != nullptr; }
    [[nodiscard]] const vox_desc& Desc() const { return m_desc; }
    [[nodiscard]] const xr_vector<Material>& Materials() const { return m_materials; }
    [[nodiscard]] const Fbox& Box() const { return m_box; }
    // The field as it is now: the main thread's. A worker takes one of its own (Acquire) and lets it go (vox_release).
    [[nodiscard]] const vox_field* Field() const { return m_field; }
    [[nodiscard]] const vox_field* Acquire() const;
    [[nodiscard]] const vox_field* Base() const { return m_base; } // with the modules' edits, before the game's
    [[nodiscard]] const vox_field* Built() const { return m_built; } // level.voxels: the ground level.ai was made on
    // Where the modules' edits differ from the ground the level was built with; invalid for nowhere.
    [[nodiscard]] const Fbox& LaidOver() const { return m_laid; }
    [[nodiscard]] vox_collider* Collider() const { return m_collider; }

    // The ground at a place, seen from above; `height` stays as it is outside the terrain.
    bool Height(float x, float z, float& height) const;
    [[nodiscard]] bool Inside(float x, float z) const;
    // The material of the topmost surface there; null outside.
    [[nodiscard]] const Material* TopMaterial(float x, float z) const;

    // Raised with every change of the field; 0: none. What changed after `serial`: an invalid box for nothing, the whole
    // terrain's when the change is too old to be known.
    [[nodiscard]] u32 Serial() const { return m_serial; }
    [[nodiscard]] Fbox ChangedSince(u32 serial) const;

    // The running game's edits, on the main thread: the collision follows at once, the picture within a few frames.
    // False for edits that were refused, with a line in the log.
    bool Edit(const vox_op* ops, u32 count, vox_edit_info* info = nullptr);
    // What the edits made of the level's own terrain, and back (a save's, VOXEL_TERRAIN.md, "Saves").
    [[nodiscard]] bool Edited() const { return m_edited; }
    static bool WriteEdits(const vox_field* field, xr_vector<u8>& out);
    // The level's own with a save's edits and nothing of what the game did since; `size` 0: a save without any.
    bool ReadEdits(const void* data, size_t size);

    void OnFrame() override;

private:
    void Adopt(vox_field* field, const vox_box& box);

    vox_field* m_field{};
    const vox_field* m_base{};
    const vox_field* m_built{};
    vox_collider* m_collider{};
    CObjectSpace* m_space{};
    vox_desc m_desc{};
    Fbox m_box, m_laid{Fbox().invalidate()};
    xr_vector<Material> m_materials;
    struct Change
    {
        u32 serial;
        Fbox box;
    };
    xr_deque<Change> m_changes;
    u32 m_serial{};
    bool m_edited{};
    mutable Lock m_lock; // the field's handle, for Acquire
};

[[nodiscard]] inline CVoxelTerrain& voxel_terrain(const IGame_Level& level)
{
    return static_cast<CVoxelTerrain&>(*level.Terrain);
}
