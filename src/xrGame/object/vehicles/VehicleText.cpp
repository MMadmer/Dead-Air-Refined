// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/VehicleText.h"

VehicleText::VehicleText(const CInifile& settings, const pcstr object, const CInifile* const model)
{
    const Place of_model{model, "car_definition"};
    if (settings.line_exist(object, "chassis"))
        m_places = {Place{&settings, settings.r_string(object, "chassis")}, of_model};
    else
        m_places = {of_model, Place{}};
}

VehicleText::Place VehicleText::of(const pcstr key) const
{
    const auto found = std::ranges::find_if(
        m_places, [&](const Place& place) { return place.config && place.config->line_exist(place.section, key); });
    return found != m_places.end() ? *found : Place{};
}
