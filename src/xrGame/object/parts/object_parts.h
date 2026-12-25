// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/xr_vector.h"

#include <string_view>
#include <type_traits>

class CGameObject;
class CPhysicsShell;
struct GameEvent;
struct SHit;

// What an object can do beside what its class is: one part is one ability, given by the class or named by the section
// (`object_parts`), with keys of its own in that section. The object owns it and calls it at the moments below
// (docs/dead-air/ENGINE_ARCHITECTURE.md, "Parts of an object"). A part that keeps something in a save has a component
// for it (save_components.h).
class ObjectPart
{
    CGameObject& m_object;

protected:
    explicit ObjectPart(CGameObject& object) : m_object(object) {}

    [[nodiscard]] CGameObject& object() const { return m_object; }
    // The body of the object while it lies in the world by itself; nullptr for one that is carried or out of sight.
    [[nodiscard]] CPhysicsShell* body() const;

public:
    virtual ~ObjectPart() = default;
    ObjectPart(const ObjectPart&) = delete;
    ObjectPart& operator=(const ObjectPart&) = delete;

    // The section is read: before the object is on a level and before its class has read keys of its own.
    virtual void load(pcstr /*section*/) {}
    // The object is on the level, whole: its state, its body and its script are there, and so is who holds it.
    virtual void spawned() {}
    // The object leaves the level.
    virtual void leaving() {}

    virtual void frame() {}
    // The object's turn in the scheduler.
    virtual void think(u32 /*dt*/) {}
    // A hit on its way to the object: what is changed here is what the object gets.
    virtual void hit(SHit& /*hit*/) {}
    virtual void event(const GameEvent& /*event*/) {}
    // The object got a body: it was put on the level, or let go of.
    virtual void body_made(CPhysicsShell& /*body*/) {}
    // Whether somebody may pick the object up now.
    [[nodiscard]] virtual bool can_be_taken() const { return true; }
};

struct ObjectPartKind
{
    enum Moment : u32
    {
        Frame = 1 << 0,
        Think = 1 << 1,
        Hit = 1 << 2,
        Event = 1 << 3,
        Body = 1 << 4,
        Taking = 1 << 5,
    };

    pcstr name; // what a section calls it
    xr_unique_ptr<ObjectPart> (*make)(CGameObject& object);
    u32 moments; // those the part has a word at: no time goes into the others
};

namespace ObjectPartDetail
{
template <typename Part>
xr_unique_ptr<ObjectPart> make(CGameObject& object)
{
    return xr_unique_ptr<ObjectPart>(xr_new<Part>(object));
}

template <typename Part>
consteval u32 moments()
{
    u32 result = 0;
    if constexpr (!std::is_same_v<decltype(&Part::frame), decltype(&ObjectPart::frame)>)
        result |= ObjectPartKind::Frame;
    if constexpr (!std::is_same_v<decltype(&Part::think), decltype(&ObjectPart::think)>)
        result |= ObjectPartKind::Think;
    if constexpr (!std::is_same_v<decltype(&Part::hit), decltype(&ObjectPart::hit)>)
        result |= ObjectPartKind::Hit;
    if constexpr (!std::is_same_v<decltype(&Part::event), decltype(&ObjectPart::event)>)
        result |= ObjectPartKind::Event;
    if constexpr (!std::is_same_v<decltype(&Part::body_made), decltype(&ObjectPart::body_made)>)
        result |= ObjectPartKind::Body;
    if constexpr (!std::is_same_v<decltype(&Part::can_be_taken), decltype(&ObjectPart::can_be_taken)>)
        result |= ObjectPartKind::Taking;
    return result;
}
} // namespace ObjectPartDetail

// The one kind of a part's class; its address is what a part is looked up by.
template <typename Part>
inline constexpr ObjectPartKind object_part_kind{
    Part::part_name, &ObjectPartDetail::make<Part>, ObjectPartDetail::moments<Part>()};

// The kind a section names, nullptr for a word that is none.
[[nodiscard]] const ObjectPartKind* find_object_part(std::string_view name);

// The parts of one object, in the order they were given; one of a kind.
class ObjectParts
{
    struct Entry
    {
        const ObjectPartKind* kind;
        xr_unique_ptr<ObjectPart> part;
    };

    xr_vector<Entry> m_entries;
    u32 m_moments{};
    bool m_spawned{};

    template <typename Call>
    void tell(const ObjectPartKind::Moment moment, Call&& call)
    {
        if (!(m_moments & moment))
            return;
        for (const Entry& entry : m_entries)
        {
            if (entry.kind->moments & moment)
                call(*entry.part);
        }
    }

public:
    // The part of the kind: the one there is, or a new one.
    ObjectPart& add(const ObjectPartKind& kind, CGameObject& object);
    [[nodiscard]] ObjectPart* find(const ObjectPartKind& kind) const;

    void load(pcstr section);
    void spawned();
    void leaving();

    void frame()
    {
        tell(ObjectPartKind::Frame, [](ObjectPart& part) { part.frame(); });
    }
    void think(const u32 dt)
    {
        tell(ObjectPartKind::Think, [dt](ObjectPart& part) { part.think(dt); });
    }
    void hit(SHit& hit)
    {
        tell(ObjectPartKind::Hit, [&hit](ObjectPart& part) { part.hit(hit); });
    }
    void event(const GameEvent& event)
    {
        tell(ObjectPartKind::Event, [&event](ObjectPart& part) { part.event(event); });
    }
    void body_made(CPhysicsShell& body)
    {
        tell(ObjectPartKind::Body, [&body](ObjectPart& part) { part.body_made(body); });
    }
    [[nodiscard]] bool can_be_taken() const;
};
