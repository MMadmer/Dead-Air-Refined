#include "stdafx.h"

#include "SectorVolume.h"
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
    float range1 = g_level_sectors->look;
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
    return static_cast<IRender_Sector::sector_id_t>(pTri->face.sector);
}

IRender_Sector::sector_id_t R_dsgraph_structure::sector_of(const Fvector& P) const
{
    const auto sector = detect_sector(P);
    return sector != IRender_Sector::INVALID_SECTOR_ID ? sector : RImplementation.get_largest_sector();
}

void R_dsgraph_structure::find_place(ISpatial& thing) const
{
    // A thing that moved less than this and met no portal stands where it did; one that moved more in a frame did not
    // walk there.
    const float still = g_level_sectors->still, step = g_level_sectors->step;

    // Those of a sector's portals that the sphere may reach.
    const auto portals_within = [this](const Fsphere& reach) {
        return [this, reach](u16 id, auto&& visit) {
            if (id >= Sectors.size())
                return; // a level's collision may name a sector it does not have
            CSector* sector = Sectors[id];
            sector->m_portal_bounds.touched(reach, [&](u32 i) {
                CPortal* portal = sector->m_portals[i];
                const auto& polygon = portal->getPoly();
                if (const CSector* beyond = portal->getSector(sector))
                    visit(PortalSide{{polygon.begin(), polygon.size()}, portal->P.n, portal->S, u16(beyond->unique_id)});
            });
        };
    };

    SpatialData& data = thing.GetSpatialData();
    SectorPlace& place = data.place;
    place.outdated = false;
    const Fvector point = thing.spatial_sector_point();
    const float way = place.known() ? place.point.distance_to(point) : flt_max;
    if (way > step)
    {
        // Under the open sky the triangle far below may be a roof's: the open air is where it is.
        const auto over = detect_sector(point, Fvector{0, 1, 0});
        place.under = sector_of(point);
        place.entered = over == IRender_Sector::INVALID_SECTOR_ID ? RImplementation.get_largest_sector() : place.under;
        place.point = point;
    }
    else if (way > 0.f)
    {
        // Every portal the way passes through lies within its length of where it began.
        const auto portals_of = portals_within({place.point, way + 2.f * g_level_sectors->portal_frame});
        const auto beyond = sector_after(u16(place.under), place.point, point, portals_of);
        const auto entered =
            place.entered == place.under ? beyond : sector_after(u16(place.entered), place.point, point, portals_of);
        if (way > still || beyond != place.under || entered != place.entered)
        {
            const bool crossed = beyond != place.under;
            place.under = sector_of(point);
            // A level's portals may leave a gap, and what came through it is not known by them: where the ray and a
            // portal agree on a passage, they are right.
            place.entered = crossed && place.under == beyond ? beyond : entered;
            place.point = point;
        }
    }

    place.sectors = {};
    place.sectors.add(place.under);
    place.sectors.add(place.entered);
    if (data.type & STYPE_RENDERABLE)
        flood_sectors(place.sectors, data.sphere, portals_within(data.sphere));
}

bool R_dsgraph_structure::sees(const SpatialData& data) const
{
    const auto through = [&](const CSector* sector) {
        if (PortalTraverser.i_marker != sector->r_marker[context_id])
            return false;
        const auto& openings = sector->r_frustums[context_id];
        return std::any_of(openings.begin(), openings.end(),
            [&](const CFrustum& view) { return view.testSphere_dirty(data.sphere.P, data.sphere.R); });
    };
    const SectorSet& in = data.place.sectors;
    if (in.everywhere())
        return std::any_of(PortalTraverser.r_sectors.begin(), PortalTraverser.r_sectors.end(), through);
    return std::any_of(in.begin(), in.end(), [&](u16 id) { return id < Sectors.size() && through(Sectors[id]); });
}

void R_dsgraph_structure::refresh_sectors()
{
    if (Sectors.empty())
        return;
    // Past the far plane: the corners of the view and the casters behind them lie there.
    auto& moved = lstRenderables;
    g_pGamePersistent->SpatialSpace.q_sphere(moved, STYPE_RENDERABLE | STYPE_LIGHTSOURCE, Device.vCameraPosition,
        g_level_sectors->things_within * env::frame().weather.far_plane);
    std::erase_if(moved, [](ISpatial* spatial) { return !spatial->GetSpatialData().place.outdated; });
    xr_parallel_for("objects: sectors", TaskRange<size_t>(0, moved.size(), 16), [&](const TaskRange<size_t>& range)
    {
        for (size_t i = range.begin(); i != range.end(); ++i)
            find_place(*moved[i]);
    });
    moved.clear();
}
} // namespace xray::render
