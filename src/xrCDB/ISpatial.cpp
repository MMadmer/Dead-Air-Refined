#include "stdafx.h"

#include "ISpatial.h"

#include <atomic>

void SpatialData::enter(ISpatial& owner)
{
    if (registered())
    {
        take();
        return;
    }
    type.item = type.space.insert(&owner, sphere, type);
    place = {};
    place.outdated = true;
}

void SpatialData::leave()
{
    if (!registered())
        return;
    type.space.remove(std::exchange(type.item, SpatialIndex::None));
    place = {};
}

void SpatialData::follow()
{
    if (registered())
        take();
}

void SpatialData::take()
{
    if (type.space.move(type.item, sphere))
    {
        place.outdated = true;
        return;
    }
    static std::atomic<u32> s_cases;
    if (const u32 cases = ++s_cases; cases <= 5 || cases % 500 == 0)
        Msg("! %s: a non-finite position (%f,%f,%f) or radius %f, the object is left where it was (case %u)",
            type.space.name(), VPUSH(sphere.P), sphere.R, cases);
    type.space.place_of(type.item, sphere);
}
