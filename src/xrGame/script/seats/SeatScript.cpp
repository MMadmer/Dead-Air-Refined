// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/seats/SeatScript.h"

#include "Common/world/ControlIntent.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "object/entity_alive.h"
#include "object/script_game_object.h"
#include "object/seats/Seat.h"
#include "creature/seats/SeatDriver.h"
#include "xrScriptEngine/script_engine.hpp"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"

namespace
{
Parts::Seats* seats_of(CScriptGameObject* object) { return object ? object->object().part<Parts::Seats>() : nullptr; }
Seat* seat_of(CScriptGameObject* object, const u32 index)
{
    const Parts::Seats* const seats = seats_of(object);
    return seats && index < seats->all().size() ? seats->seat(u16(index)) : nullptr;
}
CEntityAlive* body_of(CScriptGameObject* who) { return who ? who->object().cast_entity_alive() : nullptr; }

// A script puts him where it says: the locks are asked unless it says otherwise, the room beside the object never is.
bool sit(CScriptGameObject* who, Seat* seat, const bool force)
{
    CEntityAlive* const body = body_of(who);
    return body && seat && (force || !seat->def().lock_enter) &&
        body->sitting().take(*seat, SeatManner::Forced) == SeatAnswer::Done;
}

// nullptr: he is in no driver's seat, or he is the player.
CCustomMonster* driver_of(CScriptGameObject* who)
{
    CCustomMonster* const body = who ? who->object().cast_custom_monster() : nullptr;
    const Seat* const seat = body ? body->sitting().seat() : nullptr;
    return seat && seat->def().role == SeatRole::Driver ? body : nullptr;
}

bool drive_to(CScriptGameObject* who, const Fvector& place, const std::optional<Fvector>& ahead, const float fastest)
{
    CCustomMonster* const body = driver_of(who);
    if (body)
        body->seat_driver().go_to(place, ahead, fastest);
    return body;
}
} // namespace

namespace SeatScript
{
SeatHost* cast_holder(CScriptGameObject* object)
{
    const Parts::Seats* const seats = seats_of(object);
    return seats ? &seats->host() : nullptr;
}

SeatHost* holder_of(CScriptGameObject* object)
{
    SeatHost* const host = cast_holder(object);
    if (!host)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CGameObject : it is not a holder!");
    return host;
}

SeatHost* current_holder(CScriptGameObject* who)
{
    const CEntityAlive* const body = body_of(who);
    return body && body->sitting() ? &body->sitting().seat()->host() : nullptr;
}

CScriptGameObject* attached_vehicle(CScriptGameObject* who)
{
    const CEntityAlive* const body = body_of(who);
    return body && body->sitting() ? body->sitting().seat()->object().lua_game_object() : nullptr;
}

int seat_index(CScriptGameObject* who)
{
    const CEntityAlive* const body = body_of(who);
    return body && body->sitting() ? body->sitting().seat()->index() : -1;
}

void attach_vehicle(CScriptGameObject* who, CScriptGameObject* object, const bool force)
{
    const Parts::Seats* const seats = seats_of(object);
    sit(who, seats ? seats->first_free() : nullptr, force);
}

void detach_vehicle(CScriptGameObject* who, const bool force) { leave_seat(who, force); }

bool take_seat(CScriptGameObject* who, CScriptGameObject* object, const u32 index, const bool force)
{
    return sit(who, seat_of(object, index), force);
}

bool leave_seat(CScriptGameObject* who, const bool force)
{
    CEntityAlive* const body = body_of(who);
    const Seat* const seat = body ? body->sitting().seat() : nullptr;
    if (!seat || (seat->def().lock_exit && !force))
        return false;
    return body->sitting().leave(SeatManner::Forced) == SeatAnswer::Done;
}

void order_seat(CScriptGameObject* who, const ControlIntent& order)
{
    if (CCustomMonster* const driver = driver_of(who))
        driver->seat_driver().stop();
    if (CEntityAlive* const body = body_of(who))
        body->sitting().order(order);
}

bool seat_place(CScriptGameObject* who, CScriptGameObject* object, const u32 index, Fvector& place)
{
    const CEntityAlive* const body = body_of(who);
    const Seat* const seat = seat_of(object, index);
    return body && seat && body->sitting().find_place_by(*seat, place);
}

bool drive_to(CScriptGameObject* who, const Fvector& place, const float fastest)
{
    return ::drive_to(who, place, std::nullopt, fastest);
}

bool drive_to(CScriptGameObject* who, const Fvector& place, const float fastest, const Fvector& ahead)
{
    return ::drive_to(who, place, ahead, fastest);
}

bool drive_to_point(CScriptGameObject* who, const pcstr path, const float fastest)
{
    CCustomMonster* const body = driver_of(who);
    return body && path && body->seat_driver().go_to_point(path, fastest);
}

bool drive_along(CScriptGameObject* who, const pcstr path, const float fastest)
{
    CCustomMonster* const body = driver_of(who);
    return body && path && body->seat_driver().go_along(path, fastest);
}

bool drive_after(CScriptGameObject* who, CScriptGameObject* leader, const float gap, const float fastest)
{
    CCustomMonster* const body = driver_of(who);
    if (!body || !leader)
        return false;
    body->seat_driver().go_after(leader->object(), gap, fastest);
    return true;
}

void drive_stop(CScriptGameObject* who)
{
    if (driver_of(who))
        order_seat(who, {.held = ControlIntent::Handbrake});
}

int drive_state(CScriptGameObject* who)
{
    CCustomMonster* const body = driver_of(who);
    return int(body ? body->seat_driver().state() : SeatDriver::State::Rests);
}

int drive_point(CScriptGameObject* who)
{
    CCustomMonster* const body = driver_of(who);
    return body ? int(body->seat_driver().point()) : -1;
}

int seat_count(CScriptGameObject* object)
{
    const Parts::Seats* const seats = seats_of(object);
    return seats ? int(seats->all().size()) : 0;
}

CScriptGameObject* seat_occupant(CScriptGameObject* object, const u32 index)
{
    const Seat* const seat = seat_of(object, index);
    return seat && seat->occupant() ? seat->occupant()->lua_game_object() : nullptr;
}

pcstr seat_role(CScriptGameObject* object, const u32 index)
{
    const Seat* const seat = seat_of(object, index);
    return seat ? word_of(seat->def().role) : nullptr;
}

bool open_seat(CScriptGameObject* object, const u32 index)
{
    const Seat* const seat = seat_of(object, index);
    return seat && seat->host().opens_way(*seat);
}
} // namespace SeatScript

void SeatHost::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<SeatHost>("holder")
            .def("engaged", &SeatHost::engaged)
            .def("Action", &SeatHost::Action)
            .def("SetParam", (void (SeatHost::*)(int, Fvector)) & SeatHost::SetParam)
            .def("SetEnterLocked", &SeatHost::lock_enter)
            .def("SetExitLocked", &SeatHost::lock_exit),

        class_<ControlIntent>("seat_order")
            .enum_("action")
            [
                value("fire", int(ControlIntent::Fire)),
                value("handbrake", int(ControlIntent::Handbrake)),
                value("engine", int(ControlIntent::Engine)),
                value("lights", int(ControlIntent::Lights)),
                value("gear_up", int(ControlIntent::GearUp)),
                value("gear_down", int(ControlIntent::GearDown)),
                value("next_seat", int(ControlIntent::NextSeat))
            ]
            .def(constructor<>())
            .def_readwrite("throttle", &ControlIntent::throttle)
            .def_readwrite("brake", &ControlIntent::brake)
            .def_readwrite("steer", &ControlIntent::steer)
            .def("hold", +[](ControlIntent* self, u32 action) { self->held |= action; })
            .def("let_go", +[](ControlIntent* self, u32 action) { self->held &= ~action; })
            .def("press", +[](ControlIntent* self, u32 action) { self->pressed |= action; }),

        class_<SeatDriver>("seat_driver")
            .enum_("state")
            [
                value("rests", int(SeatDriver::State::Rests)),
                value("drives", int(SeatDriver::State::Drives)),
                value("is_there", int(SeatDriver::State::IsThere)),
                value("no_way", int(SeatDriver::State::NoWay)),
                value("cannot_drive", int(SeatDriver::State::CannotDrive))
            ]
    ];
}
