// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's objects by their ids, and how one of them is remembered by another
// (docs/dead-air/ENGINE_ARCHITECTURE.md, 5): who only reads another object keeps an ObjectRef and finds it empty once
// the object is gone; who has to do something about its end keeps an ObjectWatch.
#pragma once

#include "Common/world/ObjectHandle.h"
#include "xrCore/Delegate.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <vector>

class IGameObject;

// What is done when an object goes, for as long as whoever wants it done keeps the watch. Watches are set, cleared and
// told by the thread that owns the frame.
class ObjectWatch
{
    friend class ObjectTable;

public:
    using Reaction = Delegate<void(IGameObject*)>;

    ObjectWatch() = default;
    ~ObjectWatch() { clear(); }

    ObjectWatch(ObjectWatch&& other) noexcept { take(other); }
    ObjectWatch& operator=(ObjectWatch&& other) noexcept
    {
        if (this != &other)
        {
            clear();
            take(other);
        }
        return *this;
    }

    // The reaction is called once, with the object still whole, and the watch is over by then.
    void set(const IGameObject* object, const Reaction& reaction);
    void set(ObjectHandle object, const Reaction& reaction);
    void clear();

    [[nodiscard]] explicit operator bool() const { return m_place; }

private:
    ObjectWatch** m_place{}; // what points at this watch
    ObjectWatch* m_next{};
    Reaction m_reaction;

    void take(ObjectWatch& other);
};

// The objects that have an id, one table for the program: a handle kept past the end of a level is empty in the next
// one. Any thread reads it; CObjectList alone changes it.
class ObjectTable
{
public:
    static constexpr u16 no_id = ObjectHandle::no_id;

    [[nodiscard]] IGameObject* find(const u16 id) const { return id != no_id ? object_of(read(id)) : nullptr; }

    // Whether the object the handle was given for is there still.
    [[nodiscard]] bool holds(const ObjectHandle handle) const
    {
        return handle && generation_of(read(handle.id)) == handle.generation;
    }

    [[nodiscard]] IGameObject* find(const ObjectHandle handle) const
    {
        const u64 slot = handle ? read(handle.id) : 0;
        return generation_of(slot) == handle.generation ? object_of(slot) : nullptr;
    }

    // The handle of an object by its id: an empty one when the id is not, or no longer, this object's.
    [[nodiscard]] ObjectHandle handle(const u16 id, const IGameObject* object) const;

    // The handle of whoever has the id and, while nobody has, of the next one to get it: for ids read from a save
    // before their objects are there. The table holds it until that object is gone.
    [[nodiscard]] ObjectHandle expected(const u16 id) const
    {
        return id != no_id ? ObjectHandle{id, generation_of(read(id))} : ObjectHandle{};
    }

    // Whoever held the id before is gone from here on.
    void enter(u16 id, IGameObject* object);
    // The object leaves its id: its handles are empty from here on, and a watch that was not told is over.
    void leave(u16 id);

    void watch(u16 id, ObjectWatch& watch, const ObjectWatch::Reaction& reaction);
    // Tells everyone who watches the object, the latest first. A reaction may set and clear any watch.
    void tell(u16 id, IGameObject* object);

private:
    static constexpr int PointerBits = 48;
    static constexpr u64 PointerMask = (u64(1) << PointerBits) - 1;

    // The object in the low bits and the generation in the high ones, so that one read gets both as they were at once.
    std::atomic<u64> m_slots[no_id]{};
    ObjectWatch* m_watches[no_id]{};

    [[nodiscard]] u64 read(const u16 id) const { return m_slots[id].load(std::memory_order_acquire); }
    [[nodiscard]] static u16 generation_of(const u64 slot) { return u16(slot >> PointerBits); }
    [[nodiscard]] static IGameObject* object_of(const u64 slot)
    {
        return reinterpret_cast<IGameObject*>(slot & PointerMask);
    }
};

extern ObjectTable g_objects;

// Empty for no object and for one that has no id: not spawned yet, or gone.
[[nodiscard]] ObjectHandle handle_of(const IGameObject* object);

// A reference to an object that is empty once the object is gone, whoever has its id since. T is the object's class or
// any part of it. Any thread reads it, as it would a pointer.
template <typename T>
class ObjectRef
{
    T* m_object{};
    ObjectHandle m_handle;

public:
    ObjectRef() = default;
    ObjectRef(std::nullptr_t) {}
    ObjectRef(T* object) : ObjectRef(object, object) {}
    // A part - an interface, a component - by the object it lives and dies with.
    ObjectRef(T* part, const ObjectHandle handle) : m_object(part), m_handle(handle) {}
    ObjectRef(T* part, const IGameObject* object) : ObjectRef(part, handle_of(object))
    {
        VERIFY2(!object || m_handle, "an object without an id is remembered");
    }

    [[nodiscard]] T* get() const { return g_objects.holds(m_handle) ? m_object : nullptr; }
    operator T*() const { return get(); }
    T* operator->() const { return get(); }

    template <typename Other>
    friend bool operator==(const ObjectRef& ref, Other* object)
    {
        return ref.get() == object;
    }

    [[nodiscard]] ObjectHandle handle() const { return m_handle; }
    // It was given an object and the object is gone; a reference to nobody has lost nothing.
    [[nodiscard]] bool lost() const { return m_handle && !g_objects.holds(m_handle); }
};

// Takes out of a list whatever was about an object that is gone; the reference is a member of the entry or a function
// of it. Whoever owns the list does it at the start of a turn, and whoever reads the list in between passes over an
// empty reference.
template <typename Entries, typename Reference>
void erase_lost(Entries& entries, const Reference reference)
{
    std::erase_if(entries, [reference](const auto& entry) { return std::invoke(reference, entry).lost(); });
}
