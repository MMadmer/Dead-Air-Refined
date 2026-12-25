// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrEngine/game_object_space.h"
#include "xrCommon/xr_smart_pointers.h"

template <typename TResult>
class CScriptCallbackEx;

// What the scripts listen to on one object. Most objects have no listener, the rest one or two, while the engine asks
// at every hit, item and key: a type nobody has set costs one test of a bit. A callback keeps its place for the life of
// the object, so a handler may set and clear others while it runs.
class ObjectCallbacks
{
public:
    using Callback = CScriptCallbackEx<void>;

    ObjectCallbacks();
    ~ObjectCallbacks();
    ObjectCallbacks(const ObjectCallbacks&) = delete;
    ObjectCallbacks& operator=(const ObjectCallbacks&) = delete;

    // False in a condition when nobody listens: what a call takes some work to make is made after that test.
    [[nodiscard]] const Callback& find(GameObject::ECallbackType type) const;
    // The place of a type, made by its first setting.
    [[nodiscard]] Callback& slot(GameObject::ECallbackType type);
    // The functions set, not the subscribers.
    void clear();

private:
    struct Slot;

    xr_unique_ptr<Slot> m_first;
    // A bit for a type set. Types 64 apart share one: a script may name any number.
    u64 m_types{};

    [[nodiscard]] static u64 bit(GameObject::ECallbackType type) { return u64(1) << (u32(type) % 64); }
    [[nodiscard]] Slot* look(GameObject::ECallbackType type) const;
};
