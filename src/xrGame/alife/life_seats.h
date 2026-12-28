// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The seats of a place out of the patrol ways named after its terrain, by the rule the scripts of the base game read
// them by (gulag_general.script): <terrain>_<class>_..., for every level and without its scripts being up.
#pragma once

#include "xrLife/Map.h"
#include "xrLife/Rules.h"

class CPatrolPathStorage;

namespace LifeSeats
{
// Of a job of the scripts, by its scheme and its way. life::Activity::schemes has a bit for each.
enum class JobClass : u8
{
    Campfire,
    Sleep,
    Animpoint,
    Sniper,
    Camper,
    Guard,
    Point,
    Walker,
    Collector,
    Patrol,
    Home,
    Surge,
    Exclusive, // of its own logic
    Count
};

[[nodiscard]] JobClass ClassOf(pcstr job_section);

// Appends the seats of `place` to map.seats in the order of their kinds and fills first_seat, seats and seats_of.
void Read(life::Map& map, life::Index place, const CPatrolPathStorage& ways);

// The bit of SeatKind a class of job is done at.
[[nodiscard]] life::SeatKind SeatOf(JobClass job);
} // namespace LifeSeats
