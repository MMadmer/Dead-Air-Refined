// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "ObjectRef.h"
#include "xr_object.h"

#include <utility>

constinit ObjectTable g_objects;

ObjectHandle ObjectTable::handle(const u16 id, const IGameObject* object) const
{
    if (!object || id == no_id)
        return {};
    const u64 slot = read(id);
    if (object_of(slot) != object)
        return {};
    return {id, generation_of(slot)};
}

void ObjectTable::enter(const u16 id, IGameObject* object)
{
    const u64 address = reinterpret_cast<uintptr_t>(object);
    R_ASSERT(id != no_id && object && !(address & ~PointerMask));

    if (IGameObject* other = find(id); other && other != object)
        leave(id);
    m_slots[id].store((read(id) & ~PointerMask) | address, std::memory_order_release);
}

void ObjectTable::leave(const u16 id)
{
    while (m_watches[id])
        m_watches[id]->clear();
    m_slots[id].store(((read(id) >> PointerBits) + 1) << PointerBits, std::memory_order_release);
}

void ObjectTable::watch(const u16 id, ObjectWatch& watch, const ObjectWatch::Reaction& reaction)
{
    watch.clear();
    ObjectWatch*& first = m_watches[id];
    watch.m_reaction = reaction;
    watch.m_place = &first;
    watch.m_next = first;
    if (first)
        first->m_place = &watch.m_next;
    first = &watch;
}

void ObjectTable::tell(const u16 id, IGameObject* object)
{
    // On a list of their own: whoever starts to watch the object now is too late to be told.
    ObjectWatch* first = std::exchange(m_watches[id], nullptr);
    if (first)
        first->m_place = &first;

    while (first)
    {
        const ObjectWatch::Reaction reaction = first->m_reaction;
        first->clear();
        reaction(object);
    }
}

void ObjectWatch::set(const IGameObject* object, const Reaction& reaction) { set(handle_of(object), reaction); }

void ObjectWatch::set(const ObjectHandle object, const Reaction& reaction)
{
    VERIFY2(object, "an object without an id is watched");
    if (object)
        g_objects.watch(object.id, *this, reaction);
    else
        clear();
}

void ObjectWatch::clear()
{
    if (!m_place)
        return;
    *m_place = m_next;
    if (m_next)
        m_next->m_place = m_place;
    m_place = nullptr;
    m_next = nullptr;
}

void ObjectWatch::take(ObjectWatch& other)
{
    m_reaction = other.m_reaction;
    m_place = std::exchange(other.m_place, nullptr);
    m_next = std::exchange(other.m_next, nullptr);
    if (m_place)
        *m_place = this;
    if (m_next)
        m_next->m_place = &m_next;
}

ObjectHandle handle_of(const IGameObject* object) { return object ? g_objects.handle(object->ID(), object) : ObjectHandle{}; }
