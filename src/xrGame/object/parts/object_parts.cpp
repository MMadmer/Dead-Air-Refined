// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/parts/object_parts.h"

#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"

CPhysicsShell* ObjectPart::body() const
{
    CPhysicsShellHolder* const holder = m_object.cast_physics_shell_holder();
    return holder && m_object.getVisible() ? holder->PPhysicsShell() : nullptr;
}

ObjectPart& ObjectParts::add(const ObjectPartKind& kind, CGameObject& object)
{
    if (ObjectPart* const own = find(kind))
        return *own;
    m_moments |= kind.moments;
    m_entries.push_back({&kind, kind.make(object)});
    return *m_entries.back().part;
}

ObjectPart* ObjectParts::find(const ObjectPartKind& kind) const
{
    for (const Entry& entry : m_entries)
    {
        if (entry.kind == &kind)
            return entry.part.get();
    }
    return nullptr;
}

void ObjectParts::load(const pcstr section)
{
    for (const Entry& entry : m_entries)
        entry.part->load(section);
}

void ObjectParts::spawned()
{
    m_spawned = true;
    for (const Entry& entry : m_entries)
        entry.part->spawned();
}

void ObjectParts::leaving()
{
    // An object whose spawn failed leaves without having been there.
    if (!std::exchange(m_spawned, false))
        return;
    for (const Entry& entry : m_entries)
        entry.part->leaving();
}

bool ObjectParts::can_be_taken() const
{
    return !(m_moments & ObjectPartKind::Taking) ||
        std::ranges::all_of(m_entries, [](const Entry& entry) { return entry.part->can_be_taken(); });
}
