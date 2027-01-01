// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/EnvironmentFrame.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "da_ice.h"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/ph_ice.h"
#include "xrPhysics/ph_wind.h"

namespace
{
struct BodiesOutdoors
{
    float in_ice, wind_height;
    void Read(const Tuning::Section& in)
    {
        in(in_ice, "in_ice");
        in(wind_height, "wind_height");
    }
};
const Tuning::Table<BodiesOutdoors> g_bodies_outdoors{"engine_bodies_outdoors"};
} // namespace

bool ph_wind_blows() { return g_pGamePersistent && g_pGameLevel; }

bool ph_wind_stirs(const Fvector& pos) { return env::frame().wind.sources.Reaches(pos); }

Fvector ph_wind_at(const Fvector& pos) { return env::frame().AirAt(pos, g_bodies_outdoors->wind_height); }

bool ph_water_bears() { return da_ice_material() != u16(GAMEMTL_NONE_IDX) && da_ice_season(); }

u16 ph_contact_material(u16 material, const float* pos, float depth)
{
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    if (!m || !m->Flags.test(SGameMtl::flLiquid))
        return material;
    const u16 ice = da_ice_material();
    if (ice == u16(GAMEMTL_NONE_IDX) || depth > g_bodies_outdoors->in_ice)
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
        feet.y < surface - g_bodies_outdoors->in_ice)
        return material;
    return da_ice_holds(Fvector().set(feet.x, surface, feet.z)) ? ice : material;
}
