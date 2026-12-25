////////////////////////////////////////////////////////////////////////////
//	Created		: 25.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#ifndef DOORS_H_INCLUDED
#define DOORS_H_INCLUDED

namespace doors
{
class door;
using doors_type = xr_vector<door*>;

enum door_state : int
{
    door_state_open,
    door_state_closed,
}; // enum door_state

// The least that is reckoned with: a door is asked for this many seconds before it is reached, and from no nearer.
constexpr float g_door_length = 1.1f;
constexpr float g_door_open_time = 1.4f;
// Nobody asks for a slow gate sooner than this: who comes earlier than it is open waits for it.
constexpr float g_door_longest_open_time = 4.f;
// What almost every door keeps within. A wider or a slower one is looked for on its own.
constexpr float g_door_common_length = 2.f;
constexpr float g_door_common_open_time = 2.f;

} // namespace doors

#endif // #ifndef DOORS_H_INCLUDED
