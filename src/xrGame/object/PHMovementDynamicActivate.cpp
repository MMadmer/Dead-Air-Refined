#include "StdAfx.h"

#include "object/PHMovementControl.h"

#include "xrPhysics/PHCharacter.h"
#include "xrPhysics/IPhysicsShellHolder.h"

bool CPHMovementControl::ActivateBoxDynamic(u32 id)
{
    constexpr u32 patience = 500; // ms, before a place without room is asked again
    constexpr float same_place = 0.05f; // m
    // What is only created is there already and makes do with less room.
    constexpr float deepest = 0.01f, deepest_created = 0.1f; // m

    if (!m_character || m_character->PhysicsRefObject()->ObjectPPhysicsShell())
        return false;
    const bool existed = CharacterExist();
    if (existed && trying_times[id] != u32(-1) && Device.dwTimeGlobal - trying_times[id] < patience &&
        trying_poses[id].distance_to(m_character->BodyPosition()) < same_place)
        return false;
    if (existed && id == BoxID())
        return true;

    if (!existed)
        CreateCharacter();
    Fvector sizes;
    boxes[id].getsize(sizes);
    if (m_character->TryBox(sizes, existed ? deepest : deepest_created))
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
