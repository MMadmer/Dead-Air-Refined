// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/DrawnWater.h"

#include "Environment.h"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>

namespace env
{
namespace
{
struct DrawnWater
{
    float level, slack;
    void Read(const Tuning::Section& in)
    {
        in(level, "level", 0.f, 1.f);
        in(slack, "slack", 0.f);
    }
};
const Tuning::Table<DrawnWater> g_drawn_water{"engine_water_drawn"};
} // namespace

xr_vector<u8> drawn_water(const CDB::MODEL& model, const xr_vector<u32>& materials, const xr_vector<Fbox>& drawn)
{
    const CDB::TRI* tris = model.get_tris();
    const Fvector* verts = model.get_verts();
    xr_vector<u8> water(size_t(model.get_tris_count()), 0);
    if (drawn.empty())
        return water;

    const float level = g_drawn_water->level;
    xr_vector<Fbox> surfaces{drawn};
    for (Fbox& box : surfaces)
        box.grow(g_drawn_water->slack);
    for (size_t i = 0; i < water.size(); ++i)
    {
        const u32 material = tris[i].face.material;
        if (material >= materials.size() || !(materials[material] & SGameMtl::flLiquid))
            continue;
        const Fvector &a = verts[tris[i].verts[0]], &b = verts[tris[i].verts[1]], &c = verts[tris[i].verts[2]];
        const Fvector normal = Fvector().mknormal_non_normalized(a, b, c);
        const float length = normal.magnitude();
        if (length < EPS_S || _abs(normal.y) < level * length)
            continue;
        const Fvector middle = Fvector().add(a, b).add(c).div(3.f);
        water[i] = std::any_of(surfaces.begin(), surfaces.end(), [&](const Fbox& box) { return box.contains(middle); });
    }
    return water;
}

xr_vector<u8> drawn_water(const CDB::MODEL& model)
{
    xr_vector<u32> materials(GMLib.CountMaterial(), 0);
    for (u32 i = 0; i < materials.size(); ++i)
        if (const SGameMtl* material = GMLib.GetMaterialByIdx(u16(i)))
            materials[i] = material->Flags.get();
    return drawn_water(model, materials, services().level_water);
}
} // namespace env
