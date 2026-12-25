// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

class CScriptGameObject;
class SeatHost;
struct ControlIntent;

// What scripts do with seats: functions of `game_object`. A seat is told by its number, the first one is 0.
// `force`: a lock notwithstanding.
namespace SeatScript
{
// nullptr: nobody can sit on the object.
SeatHost* cast_holder(CScriptGameObject* object);
// The same, and the log is told when there is none.
SeatHost* holder_of(CScriptGameObject* object);

// On somebody alive: what he sits on.
SeatHost* current_holder(CScriptGameObject* who);
CScriptGameObject* attached_vehicle(CScriptGameObject* who);
int seat_index(CScriptGameObject* who); // -1: he sits nowhere

// He takes the first empty seat, the driver's before the others.
void attach_vehicle(CScriptGameObject* who, CScriptGameObject* object, bool force);
void detach_vehicle(CScriptGameObject* who, bool force);
bool take_seat(CScriptGameObject* who, CScriptGameObject* object, u32 index, bool force);
bool leave_seat(CScriptGameObject* who, bool force);
// What he does with his seat until the next order. The player has his own hands.
void order_seat(CScriptGameObject* who, const ControlIntent& order);
// Where he stands to get into a seat; false: there is no room for him.
bool seat_place(CScriptGameObject* who, CScriptGameObject* object, u32 index, Fvector& place);

// What an NPC in a driver's seat does by himself, until another word or until he is out of the seat; false: he sits in
// none, or there is nothing to go by. Speeds in metres a second, 0: as fast as it goes.
bool drive_to(CScriptGameObject* who, const Fvector& place, float fastest);
bool drive_to(CScriptGameObject* who, const Fvector& place, float fastest, const Fvector& ahead);
bool drive_to_point(CScriptGameObject* who, pcstr path, float fastest); // the first one of the path
bool drive_along(CScriptGameObject* who, pcstr path, float fastest);
bool drive_after(CScriptGameObject* who, CScriptGameObject* leader, float gap, float fastest);
void drive_stop(CScriptGameObject* who); // where he is
int drive_state(CScriptGameObject* who); // SeatDriver::State
int drive_point(CScriptGameObject* who); // of his path, -1: he has been at none

// On the object.
int seat_count(CScriptGameObject* object);
CScriptGameObject* seat_occupant(CScriptGameObject* object, u32 index);
pcstr seat_role(CScriptGameObject* object, u32 index); // as the section says it; nullptr: there is no such seat
bool open_seat(CScriptGameObject* object, u32 index); // true: the way to it is open
} // namespace SeatScript
