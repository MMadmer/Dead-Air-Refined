// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "ph_ice.h"
#include "xrEngine/da_climate.h"
#include "xrEngine/da_ice.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
// How far a body may reach under the surface and still be lying on the ice: a boot's sole on it, a body's curve. Deeper
// is a body standing in the water through it.
constexpr float ice_contact_depth = 0.25f;
} // namespace

bool ph_water_bears()
{
    return da_climate_enabled() && da_ice_material() != u16(GAMEMTL_NONE_IDX) &&
        da_climate_ice_strength(1.f, false) >= da_ice_cfg().hold;
}

u16 ph_contact_material(u16 material, const float* pos, float depth)
{
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    if (!m || !m->Flags.test(SGameMtl::flLiquid))
        return material;
    const u16 ice = da_ice_material();
    if (ice == u16(GAMEMTL_NONE_IDX) || depth > ice_contact_depth)
        return material;
    return da_ice_holds(Fvector().set(pos[0], pos[1], pos[2])) ? ice : material;
}

u16 ph_foot_material(u16 material, const Fvector& feet)
{
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    if (!m || !m->Flags.test(SGameMtl::flLiquid) || !g_pGamePersistent)
        return material;
    const u16 ice = da_ice_material();
    float surface = 0.f, bed = 0.f;
    if (ice == u16(GAMEMTL_NONE_IDX) || !env::frame().water.map->At(feet, surface, bed) ||
        feet.y < surface - ice_contact_depth)
        return material;
    return da_ice_holds(Fvector().set(feet.x, surface, feet.z)) ? ice : material;
}
