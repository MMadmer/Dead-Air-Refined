// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/object_callbacks.h"

#include "xrScriptEngine/script_callback_ex.h"

struct ObjectCallbacks::Slot
{
    GameObject::ECallbackType type;
    Callback callback;
    xr_unique_ptr<Slot> next;
};

ObjectCallbacks::ObjectCallbacks() = default;
ObjectCallbacks::~ObjectCallbacks() = default;

ObjectCallbacks::Slot* ObjectCallbacks::look(const GameObject::ECallbackType type) const
{
    if (!(m_types & bit(type)))
        return nullptr;
    Slot* slot = m_first.get();
    while (slot && slot->type != type)
        slot = slot->next.get();
    return slot;
}

const ObjectCallbacks::Callback& ObjectCallbacks::find(const GameObject::ECallbackType type) const
{
    static const Callback nobody;
    const Slot* slot = look(type);
    return slot ? slot->callback : nobody;
}

ObjectCallbacks::Callback& ObjectCallbacks::slot(const GameObject::ECallbackType type)
{
    if (Slot* known = look(type))
        return known->callback;
    auto slot = xr_make_unique<Slot>();
    slot->type = type;
    slot->next = std::move(m_first);
    m_first = std::move(slot);
    m_types |= bit(type);
    return m_first->callback;
}

void ObjectCallbacks::clear()
{
    for (Slot* slot = m_first.get(); slot; slot = slot->next.get())
        slot->callback.clear();
}
