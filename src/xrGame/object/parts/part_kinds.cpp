// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/parts/object_parts.h"

#include "object/parts/artefact_parts.h"
#include "object/parts/fragile_part.h"
#include "object/parts/script_part.h"
#include "object/seats/Seat.h"
#include "object/seats/Turrets.h"
#include "object/vehicles/Chassis.h"

namespace
{
// Every part a section can name in `object_parts` (docs/dead-air/MODDING.md, "Parts of an object").
constexpr const ObjectPartKind* named_parts[] = {
    &object_part_kind<Parts::Rolling>,
    &object_part_kind<Parts::Levitation>,
    &object_part_kind<Parts::Discharge>,
    &object_part_kind<Parts::Leaping>,
    &object_part_kind<Parts::Fragile>,
    &object_part_kind<Parts::Script>,
    &object_part_kind<Parts::Seats>,
    &object_part_kind<Parts::Turrets>,
    &object_part_kind<Parts::Chassis>,
};
} // namespace

const ObjectPartKind* find_object_part(const std::string_view name)
{
    const auto found = std::ranges::find(named_parts, name, [](const ObjectPartKind* kind) { return std::string_view(kind->name); });
    return found != std::end(named_parts) ? *found : nullptr;
}
