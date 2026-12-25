// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/loose_things.h"

#include "xrEngine/xr_object.h"

namespace loose
{
Support::Support(IGameObject* object, const Fvector& place) : m_object(object), m_place(place)
{
    if (object)
        Fmatrix().invert(object->XFORM()).transform_tiny(m_on_object, place);
}

bool Support::gone() const
{
    constexpr float slack = 0.02f;
    if (!*this)
        return false;
    const IGameObject* object = m_object;
    if (!object)
        return true;
    Fvector place;
    object->XFORM().transform_tiny(place, m_on_object);
    return place.distance_to_sqr(m_place) > _sqr(slack);
}
} // namespace loose
