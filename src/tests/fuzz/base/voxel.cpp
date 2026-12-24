// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "../fuzz.h"

#include "xrVoxel/xrVoxel.h"

namespace
{
struct Released
{
    vox_field* field;
    ~Released()
    {
        if (field)
            vox_release(field);
    }
};

vox_field* flat_field()
{
    const vox_desc size{{0.f, 0.f, 0.f}, 1.f, {64, 64}, 64};
    const vox_material earth{"earth", "ston\\earth", "default", 4.f, 0, 0, VOX_MATERIAL_GRASS};
    return vox_create(&size, &earth, 1, 20.f);
}

const vox_field* ground()
{
    static const Released field{flat_field()};
    return field.field;
}

vox_field* dug()
{
    vox_op dig{};
    dig.kind = VOX_DIG;
    dig.shape = VOX_ROUND;
    dig.a[0] = dig.b[0] = dig.a[2] = dig.b[2] = 30.f;
    dig.a[1] = dig.b[1] = 20.f;
    dig.size[0] = 5.f;
    dig.strength = 1.f;
    dig.material = VOX_NO_MATERIAL;
    return vox_edit(ground(), &dig, 1, nullptr);
}

void add(void* seeds, const void* data, uint64_t size)
{
    std::vector<u8>& file = static_cast<fuzz::Seeds*>(seeds)->files.back();
    file.insert(file.end(), static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
}

void use(const vox_field* field)
{
    vox_box box;
    vox_bounds(field, &box);
    vox_height_at(field, 30.f, 30.f);
    vox_hash(field);
    if (vox_mesh* mesh = vox_build_mesh(field, 0, 0, 0, 0))
        vox_mesh_free(mesh);
}
} // namespace

FUZZ(voxels)
{
    const Released field{vox_load(bytes.data(), bytes.size())};
    if (field.field)
        use(field.field);
}
SEEDS(voxels)
{
    seeds.files.resize(1);
    const Released field{dug()};
    vox_save(field.field, &add, &seeds);
}

FUZZ(voxel_edits)
{
    vox_box box;
    const Released field{vox_load_edits(ground(), bytes.data(), bytes.size(), &box)};
    if (field.field)
        use(field.field);
}
SEEDS(voxel_edits)
{
    seeds.files.resize(1);
    const Released field{dug()};
    vox_save_edits(field.field, &add, &seeds);
}
