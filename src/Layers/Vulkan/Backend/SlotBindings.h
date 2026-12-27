// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_constants.h"

#include <bit>

namespace xray::render
{
// What one command list has given the stages' slots of one kind (views, samplers). A slot given what it holds costs
// nothing; the changes between two draws reach the context as runs of slots.
template <typename Object, u32 Slots>
class SlotBindings
{
    static_assert(Slots <= 32);

    struct Stage
    {
        Object* objects[Slots];
        u32 known;   // the slots whose content in the context is told by `objects`
        u32 bound;   // the known ones that hold an object
        u32 changed; // the known ones the context has not been told of yet
    };
    Stage m_stages[u32(gvk::Stage::Count)]{};
    u32 m_changed{}; // the stages with changed slots

public:
    static constexpr u32 kSlots = Slots;

    // Nothing is known of the context any more: whatever is set next reaches it.
    void forget()
    {
        for (Stage& stage : m_stages)
            stage.known = stage.bound = stage.changed = 0;
        m_changed = 0;
    }

    bool holds(gvk::Stage stage, u32 slot, const Object* object) const
    {
        const Stage& s = m_stages[u32(stage)];
        return (s.known >> slot & 1) && s.objects[slot] == object;
    }

    // Null for a slot that is not known.
    Object* at(gvk::Stage stage, u32 slot) const
    {
        const Stage& s = m_stages[u32(stage)];
        return slot < Slots && s.known >> slot & 1 ? s.objects[slot] : nullptr;
    }

    // The slots that hold an object.
    u32 bound(gvk::Stage stage) const { return m_stages[u32(stage)].bound; }

    void set(gvk::Stage stage, u32 slot, Object* object)
    {
        VERIFY(slot < Slots);
        if (holds(stage, slot, object))
            return;
        Stage& s = m_stages[u32(stage)];
        const u32 bit = 1u << slot;
        s.objects[slot] = object;
        s.known |= bit;
        s.changed |= bit;
        s.bound = object ? s.bound | bit : s.bound & ~bit;
        m_changed |= 1u << u32(stage);
    }

    // send(stage, first, count, objects): a run from a changed slot to a changed one, the unchanged ones between them
    // said again, an unknown one never.
    template <typename Send>
    void flush(Send&& send)
    {
        for (; m_changed; m_changed &= m_changed - 1)
        {
            const u32 index = u32(std::countr_zero(m_changed));
            Stage& s = m_stages[index];
            while (s.changed)
            {
                const u32 first = u32(std::countr_zero(s.changed));
                const u32 known = u32(std::countr_one(s.known >> first));
                const u32 run = s.changed & (~0u >> (32 - known) << first);
                const u32 last = 31 - u32(std::countl_zero(run));
                send(gvk::Stage(index), first, last - first + 1, s.objects + first);
                s.changed &= ~run;
            }
        }
    }
};
} // namespace xray::render
