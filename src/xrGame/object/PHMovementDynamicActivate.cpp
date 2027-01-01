#include "StdAfx.h"

#include "object/PHMovementControl.h"

#include "xrPhysics/PHCharacter.h"
#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrCore/Tuning.h"

namespace
{
struct StandingRoom
{
    float deepest, deepest_made;
    u32 asks_again;
    float same_place;

    void Read(const Tuning::Section& in)
    {
        in(deepest, "deepest");
        in(deepest_made, "deepest_made");
        in(asks_again, "asks_again");
        in(same_place, "same_place");
    }
};
const Tuning::Table<StandingRoom> g_standing_room{"engine_standing_room"};
}

bool CPHMovementControl::HasRoomForBox(u32 id) const
{
    Fvector sizes;
    boxes[id].getsize(sizes);
    return m_character && m_character->HasRoomFor(sizes, g_standing_room->deepest);
}

bool CPHMovementControl::ActivateBoxDynamic(u32 id)
{
    const StandingRoom& room = *g_standing_room;
    if (!m_character || m_character->PhysicsRefObject()->ObjectPPhysicsShell())
        return false;
    const bool existed = CharacterExist();
    if (existed && trying_times[id] != u32(-1) && Device.dwTimeGlobal - trying_times[id] < room.asks_again &&
        trying_poses[id].distance_to(m_character->BodyPosition()) < room.same_place)
        return false;
    if (existed && id == BoxID())
        return true;

    if (!existed)
        CreateCharacter();
    Fvector sizes;
    boxes[id].getsize(sizes);
    if (m_character->TryBox(sizes, existed ? room.deepest : room.deepest_made))
    {
        m_dwCurBox = id;
        aabb = boxes[id];
        trying_times[id] = u32(-1);
        return true;
    }
    if (existed)
    {
        trying_times[id] = Device.dwTimeGlobal;
        trying_poses[id] = m_character->BodyPosition();
    }
    else
        DestroyCharacter();
    return false;
}
