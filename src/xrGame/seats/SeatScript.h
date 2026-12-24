// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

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

// On the object.
int seat_count(CScriptGameObject* object);
CScriptGameObject* seat_occupant(CScriptGameObject* object, u32 index);
} // namespace SeatScript
