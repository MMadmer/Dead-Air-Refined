// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/SeatOccupant.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/IKLimbsController.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/entity_alive.h"
#include "player/CameraClearance.h"
#include "object/script_game_object.h"
#include "place/seats/ExitSearch.h"
#include "object/seats/Seat.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "Common/math/BoxSweep.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seats.ltx
struct RoomToStand
{
    float touches, threshold, aside, ground_within;

    void Read(const Tuning::Section& in)
    {
        in(touches, "touches");
        in(threshold, "threshold");
        in(aside, "aside");
        in(ground_within, "ground_within");
    }
};
const Tuning::Table<RoomToStand> g_room_to_stand{"engine_seats_room"};

// The room for a body among what stands on the level.
class RoomForBody final : public ExitRoom
{
    const CEntityAlive& m_body;
    Fvector m_half;
    mutable CameraClearance m_things;

    // The player is no obstacle to a camera, and that is what the clearance was made for.
    bool meets_player(const Fvector& feet) const
    {
        const IGameObject* const player = Level().CurrentEntity();
        if (!player || player == &m_body)
            return false;
        const Fvector between = Fvector(player->Position()).sub(feet);
        return _sqr(between.x) + _sqr(between.z) < _sqr(m_half.x * 2.f) && _abs(between.y) < m_half.y * 2.f;
    }

public:
    RoomForBody(const CEntityAlive& body, const float radius, const float height)
        : m_body(body)
    {
        const float touches = g_room_to_stand->touches;
        m_half.set(radius - touches, height * 0.5f - touches, radius - touches);
    }

    bool stands(const Fvector& point, Fvector& feet) const override
    {
        const float aside = g_room_to_stand->aside, fall = g_room_to_stand->ground_within;
        const Fvector up{0.f, 1.f, 0.f};
        const Fvector centre = Fvector(point).mad(up, m_half.y + g_room_to_stand->threshold);
        BoxSweep::Box box{centre, {{1.f, 0.f, 0.f}, up, {0.f, 0.f, 1.f}}, m_half};

        const Fvector around = Fvector(m_half).add(aside);
        Fbox region;
        region.set(Fvector(box.centre).sub(around), Fvector(box.centre).add(around));
        region.vMin.y -= fall;
        m_things.gather(region, &m_body, false);

        const Fvector wanted = box.centre;
        m_things.get_out(box);
        if (wanted.distance_to(box.centre) > aside || !m_things.is_free(box))
            return false;
        const float share = m_things.free_share(box, {0.f, -fall, 0.f});
        if (share >= 1.f)
            return false;
        feet = box.centre;
        feet.y -= fall * share + m_half.y;
        return !meets_player(feet);
    }

    bool passes(const Fvector& from, const Fvector& to) const override
    {
        Fvector way = Fvector(to).sub(from);
        const float length = way.magnitude();
        return length < EPS_L ||
            !Level().ObjectSpace.RayTest(from, way.div(length), length, collide::rqtStatic, nullptr, nullptr);
    }
};
} // namespace

bool SeatOccupant::carries(const CGameObject& object) const
{
    for (const CGameObject* under = &object; under;)
    {
        if (under == &m_body)
            return true;
        const CEntityAlive* const rider = const_cast<CGameObject*>(under)->cast_entity_alive();
        under = rider && rider->sitting().seat() ? &rider->sitting().seat()->object() : nullptr;
    }
    return false;
}

void SeatOccupant::tell(const GameObject::ECallbackType callback, const CGameObject& object) const
{
    if (const auto& listener = m_body.callback(callback))
        listener(object.lua_game_object());
}

SeatAnswer SeatOccupant::take(Seat& seat, const SeatManner manner)
{
    if (m_seat == &seat)
        return SeatAnswer::Done;
    if (m_leaves || seat.occupant() || !seat.host().holds_together() || !m_body.can_sit() || carries(seat.object()) ||
        (manner == SeatManner::Asked && seat.def().lock_enter))
        return SeatAnswer::Refused;

    const bool goes_over = m_seat && &m_seat->seats() == &seat.seats();
    if (goes_over)
        vacate();
    else if (const SeatAnswer answer = leave(manner); answer != SeatAnswer::Done)
        return answer;

    m_seat = &seat;
    seat.m_occupant = &m_body;
    seat.look_ahead();
    seat.release_controls();
    seat.object().processing_activate();
    seat.host().seat_taken(seat);
    m_body.sat_down(seat);
    if (!goes_over)
        tell(GameObject::eAttachVehicle, seat.object());
    return SeatAnswer::Done;
}

SeatAnswer SeatOccupant::leave(const SeatManner manner, const std::span<const Fvector> exits)
{
    if (!m_seat || m_leaves)
        return SeatAnswer::Done;
    Seat& seat = *m_seat;
    if (manner == SeatManner::Asked && seat.def().lock_exit)
        return SeatAnswer::Refused;

    Fvector feet;
    if (!find_exit(seat, exits, feet))
    {
        if (manner == SeatManner::Asked)
            return SeatAnswer::NoRoom;
        feet = m_body.Position();
    }
    const Fvector velocity = seat.host().velocity_at(feet);

    // The scripts are told while he answers for the seat still.
    m_leaves = true;
    vacate();
    tell(GameObject::eDetachVehicle, seat.object());
    m_leaves = false;
    m_seat = nullptr;
    m_body.got_up(seat, feet, velocity);
    return SeatAnswer::Done;
}

void SeatOccupant::drop()
{
    if (m_seat)
        vacate();
    m_seat = nullptr;
}

void SeatOccupant::vacate()
{
    m_seat->m_occupant = nullptr;
    m_order = {};
    m_body.seat_vacated();
    if (CIKLimbsController* const limbs = m_body.character_ik_controller())
        limbs->Hold({});
    m_seat->host().seat_left(*m_seat, m_body);
    m_seat->object().processing_deactivate();
}

bool SeatOccupant::find_exit(const Seat& seat, const std::span<const Fvector> asked, Fvector& feet) const
{
    xr_vector<Fvector> named(asked.begin(), asked.end());
    // Who stayed where he stood gets up there.
    const bool stays = !seat.def().placed;
    Fvector middle;
    m_body.Center(middle);
    return find_room(seat, middle, named, stays ? &m_body.Position() : nullptr, feet);
}

bool SeatOccupant::find_place_by(const Seat& seat, Fvector& feet) const
{
    Fvector middle;
    if (Fmatrix there; seat.place(there))
        middle = there.c;
    else
        seat.object().Center(middle);
    xr_vector<Fvector> named;
    return find_room(seat, middle, named, nullptr, feet);
}

bool SeatOccupant::find_room(
    const Seat& seat, const Fvector& from, xr_vector<Fvector>& named, const Fvector* const last, Fvector& feet) const
{
    const CGameObject& object = seat.object();
    const Fbox& body = m_body.character_physics_support()->movement()->Boxes()[0];

    ExitSearch search;
    search.object = object.XFORM();
    search.bounds = object.BoundingBox();
    search.radius = std::max(body.vMax.x - body.vMin.x, body.vMax.z - body.vMin.z) * 0.5f;
    search.middle = (body.vMax.y - body.vMin.y) * 0.5f;
    search.from = from;

    for (const Fvector& exit : seat.def().exits)
        search.object.transform_tiny(named.emplace_back(), exit);
    seat.host().places_by(seat, named);
    if (last)
        named.push_back(*last);
    search.named = named;
    return search.find(RoomForBody(m_body, search.radius, search.middle * 2.f), feet);
}

bool SeatOccupant::on_feet() const { return !m_seat || !m_seat->def().placed; }

void SeatOccupant::follow()
{
    if (!m_seat)
        return;
    // The object may be further down the list of this frame.
    Level().Objects.SingleUpdate(&m_seat->object());
    // Its turn may have thrown him off.
    if (!m_seat)
        return;
    if (Fmatrix there; m_seat->place(there))
        m_body.XFORM().set(there);
    hold_on();
}

// His hands and feet stay on the controls, but for hands that carry something.
void SeatOccupant::hold_on() const
{
    CIKLimbsController* const limbs = m_body.character_ik_controller();
    if (!limbs)
        return;
    CInventoryOwner* const owner = m_body.cast_inventory_owner();
    limbs->Hold(m_seat->holds(!owner || !owner->inventory().ActiveItem()));
}

ControlIntent SeatOccupant::take_order()
{
    const ControlIntent now = m_order;
    m_order.pressed = m_order.released = 0;
    m_order.look = {0.f, 0.f};
    return now;
}

void SeatOccupant::control(const ControlIntent& intent) const
{
    if (m_seat)
        m_seat->control(intent);
}
