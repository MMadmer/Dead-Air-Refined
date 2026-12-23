#include "stdafx.h"

#include "ISpatial.h"

#include <atomic>

SpatialBase::~SpatialBase() { spatial_unregister(); }

void SpatialBase::spatial_register()
{
    if (spatial_registered())
    {
        spatial_take();
        return;
    }
    spatial.type.item = spatial.type.space.insert(this, spatial.sphere, spatial.type);
    spatial.sector_id = IRender_Sector::INVALID_SECTOR_ID;
    spatial.sector_outdated = true;
}

void SpatialBase::spatial_unregister()
{
    if (!spatial_registered())
        return;
    spatial.type.space.remove(std::exchange(spatial.type.item, SpatialIndex::None));
    spatial.sector_id = IRender_Sector::INVALID_SECTOR_ID;
}

void SpatialBase::spatial_move()
{
    if (spatial_registered())
        spatial_take();
}

void SpatialBase::spatial_take()
{
    if (spatial.type.space.move(spatial.type.item, spatial.sphere))
    {
        spatial.sector_outdated = true;
        return;
    }
    static std::atomic<u32> s_cases;
    if (const u32 cases = ++s_cases; cases <= 5 || cases % 500 == 0)
        Msg("! %s: a non-finite position (%f,%f,%f) or radius %f, the object is left where it was (case %u)",
            spatial.type.space.name(), VPUSH(spatial.sphere.P), spatial.sphere.R, cases);
    spatial.type.space.place_of(spatial.type.item, spatial.sphere);
}

void SpatialBase::spatial_updatesector(IRender_Sector::sector_id_t sector_id)
{
    if (!spatial.sector_outdated)
        return;
    spatial.sector_outdated = false;
    if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
        spatial.sector_id = sector_id;
}
