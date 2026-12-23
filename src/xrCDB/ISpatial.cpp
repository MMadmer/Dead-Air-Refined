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
    spatial.place = {};
    spatial.place.outdated = true;
}

void SpatialBase::spatial_unregister()
{
    if (!spatial_registered())
        return;
    spatial.type.space.remove(std::exchange(spatial.type.item, SpatialIndex::None));
    spatial.place = {};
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
        spatial.place.outdated = true;
        return;
    }
    static std::atomic<u32> s_cases;
    if (const u32 cases = ++s_cases; cases <= 5 || cases % 500 == 0)
        Msg("! %s: a non-finite position (%f,%f,%f) or radius %f, the object is left where it was (case %u)",
            spatial.type.space.name(), VPUSH(spatial.sphere.P), spatial.sphere.R, cases);
    spatial.type.space.place_of(spatial.type.item, spatial.sphere);
}
