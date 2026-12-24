// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/xr_ini.h"
#include "xrCore/xrstring.h"

#include <array>

// What is written of a vehicle: in the section of the configs its object names in `chassis`, then in [car_definition] of its
// model. A key is read from the first of them that has it (docs/dead-air/MODDING.md, "Vehicles").
class VehicleText
{
public:
    struct Place
    {
        const CInifile* config{};
        shared_str section;
    };

private:
    std::array<Place, 2> m_places;

public:
    VehicleText() = default;
    // The section of the object, and the user data of its model or null.
    VehicleText(const CInifile& settings, pcstr object, const CInifile* model);

    // Where it is said what the vehicle is made of. Nothing promises that the section is there.
    [[nodiscard]] const Place& first() const { return m_places.front(); }
    // Where the key stands; without a config: nowhere.
    [[nodiscard]] Place of(pcstr key) const;

    template <typename T>
    [[nodiscard]] T read(const pcstr key, const T otherwise) const
    {
        const Place place = of(key);
        return place.config ? place.config->read<T>(place.section, key) : otherwise;
    }
};
