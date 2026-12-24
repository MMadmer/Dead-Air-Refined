#include "stdafx.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
IRender_Sector::sector_id_t R_dsgraph_structure::detect_sector(const Fvector& P) const
{
    const auto sector = detect_sector(P, Fvector{0, -1, 0});
    return sector != IRender_Sector::INVALID_SECTOR_ID ? sector : detect_sector(P, Fvector{0, 1, 0});
}

IRender_Sector::sector_id_t R_dsgraph_structure::detect_sector(const Fvector& P, const Fvector& dir) const
{
    static thread_local xrXRC Sectors_xrc("sectors");

    // Portals model
    int id1 = -1;
    float range1 = 500.f;
    if (RImplementation.rmPortals)
    {
        Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, RImplementation.rmPortals, P, dir, range1);
        if (Sectors_xrc.r_count())
        {
            CDB::RESULT* RP1 = Sectors_xrc.r_begin();
            id1 = RP1->id;
            range1 = RP1->range;
        }
    }

    // Geometry model
    int id2 = -1;
    float range2 = range1;
    Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, g_pWorld->ObjectSpace.GetStaticModel(), P, dir, range2);
    if (Sectors_xrc.r_count())
    {
        CDB::RESULT* RP2 = Sectors_xrc.r_begin();
        id2 = RP2->id;
        range2 = RP2->range;
    }

    // Select ID
    int ID;
    if (id1 >= 0)
    {
        if (id2 >= 0)
            ID = (range1 <= range2 + EPS) ? id1 : id2; // both was found
        else
            ID = id1; // only id1 found
    }
    else if (id2 >= 0)
        ID = id2; // only id2 found
    else
        return IRender_Sector::INVALID_SECTOR_ID;

    if (ID == id1)
    {
        // Take sector, facing to our point from portal
        CDB::TRI* pTri = RImplementation.rmPortals->get_tris() + ID;
        CPortal* pPortal = Portals[pTri->dummy];
        return pPortal->getSectorFacing(P)->unique_id;
    }
    // The voxel terrain lies behind the static triangles and belongs to the level's open air.
    if (ID >= int(g_pWorld->ObjectSpace.GetStaticModel()->get_tris_count()))
        return RImplementation.get_largest_sector();
    // Take triangle at ID and use it's Sector
    CDB::TRI* pTri = g_pWorld->ObjectSpace.GetStaticTris() + ID;
    return static_cast<IRender_Sector::sector_id_t>(pTri->sector);
}

IRender_Sector::sector_id_t R_dsgraph_structure::sector_of(const Fvector& P) const
{
    const auto sector = detect_sector(P);
    return sector != IRender_Sector::INVALID_SECTOR_ID ? sector : RImplementation.get_largest_sector();
}

void R_dsgraph_structure::refresh_sectors()
{
    if (Sectors.empty())
        return;
    // Twice the far plane: the corners of the view and the casters behind them lie past it.
    auto& moved = lstRenderables;
    g_pGamePersistent->SpatialSpace.q_sphere(moved, STYPE_RENDERABLE | STYPE_LIGHTSOURCE, Device.vCameraPosition,
        2.f * env::frame().weather.far_plane);
    std::erase_if(moved, [](ISpatial* spatial) { return !spatial->GetSpatialData().sector_outdated; });
    xr_parallel_for(TaskRange<size_t>(0, moved.size(), 16), [&](const TaskRange<size_t>& range)
    {
        const Prof::Zone zone("objects: sectors");
        for (size_t i = range.begin(); i != range.end(); ++i)
            moved[i]->spatial_updatesector(sector_of(moved[i]->spatial_sector_point()));
    });
    moved.clear();
}
} // namespace xray::render
