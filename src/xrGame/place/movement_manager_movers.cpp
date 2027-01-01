// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Movement manager: the doors, gates, lifts and platforms on the way ahead.
#include "StdAfx.h"

#include "creature/movement_manager.h"
#include "creature/CustomMonster.h"
#include "base/ai_space.h"
#include "creature/detail_path_manager.h"
#include "creature/doors_actor.h"
#include "creature/doors_manager.h"
#include "creature/drives/ground_drive.h"
#include "creature/movers.h"
#include "Common/world/Mover.h"
#include "object/GameObject.h"
#include "xrNav/Path.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\moving_things.ltx
struct MovingAhead
{
    float looks_ahead;

    void Read(const Tuning::Section& in) { in(looks_ahead, "looks_ahead"); }
};
const Tuning::Table<MovingAhead> g_moving_ahead{"engine_moving_things_ahead"};
}

void CMovementManager::open_doors() { m_doors_actor = xr_make_unique<doors::actor>(object()); }

void CMovementManager::on_death() { m_doors_actor.reset(); }

// Every straight piece of the way ahead with the distance to its beginning, until the visitor answers that it is enough.
template <typename Visitor>
bool CMovementManager::look_along_path(float max_distance, const Visitor& visitor) const
{
    if (!actual() || path().empty())
        return false;

    const auto& points = detail().path();
    float gone = 0.f;
    for (size_t i = detail().curr_travel_point_index(); i + 1 < points.size() && gone <= max_distance; ++i)
    {
        Fvector from = points[i].position;
        const Fvector& to = points[i + 1].position;
        if (gone == 0.f)
        {
            // Of the piece it is on only the rest is ahead.
            const Fvector way = Fvector().sub(to, from);
            const float length = way.square_magnitude();
            if (length > EPS_S)
                from.mad(way, clampr(Fvector().sub(object().Position(), from).dotproduct(way) / length, 0.f, 1.f));
        }
        const float length = from.distance_to(to);
        if (fis_zero(length))
            continue;
        if (visitor(from, to, gone, length))
            return true;
        gone += length;
    }
    return false;
}

bool CMovementManager::is_going_into(const Mover& mover, float phase, float max_distance, float body) const
{
    const MoverWalker walker{.radius = body};
    for (size_t leaf = 0; leaf < mover.leaves.size(); ++leaf)
    {
        const Fobb box = mover.box(leaf, phase);
        if (look_along_path(max_distance, [&](const Fvector& from, const Fvector& to, float gone, float length) {
                const std::optional<float> met = Mover::touches(box, from, to, walker);
                return met && gone + length * *met <= max_distance;
            }))
            return true;
    }
    return false;
}

bool CMovementManager::waits_for_mover(float time_delta)
{
    const float speed = old_desirable_speed(), ahead = speed * g_moving_ahead->looks_ahead;
    const Fvector& here = object().Position();
    bool in_the_way = false;
    if (enabled() && speed > EPS_L && movers::any_near(here, ahead + MoverWalker().height))
    {
        // Who is touched already goes on: standing still would not take it out of the way.
        if (movers::meets(here, here, 0.f, 0.f))
            return false;
        in_the_way = look_along_path(ahead, [&](const Fvector& from, const Fvector& to, float gone, float length) {
            return movers::meets(from, to, gone / speed, (gone + length) / speed).has_value();
        });
    }
    return m_patience.waits(in_the_way, time_delta);
}

bool CMovementManager::has_to_stand(const GroundDrive& drive, float time_delta)
{
    if (!drive.held_up())
        return false;
    m_waits = (m_doors_actor && !ai().doors().actualize_doors_state(*m_doors_actor, old_desirable_speed())) ||
        waits_for_mover(time_delta);
    return m_waits;
}

Fvector CMovementManager::stand_on_path(GroundDrive& drive, float time_delta)
{
    const float speed = old_desirable_speed();
    set_desirable_speed(0.f);
    const Fvector place = drive.follow(time_delta);
    set_desirable_speed(speed);
    return place;
}

Fvector CMovementManager::move_along_path(GroundDrive& drive, float time_delta)
{
    return has_to_stand(drive, time_delta) ? stand_on_path(drive, time_delta) : drive.follow(time_delta);
}
