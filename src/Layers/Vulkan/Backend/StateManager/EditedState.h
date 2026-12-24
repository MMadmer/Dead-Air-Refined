// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A fixed state the way a context keeps it: the object a pass brought, and what was changed over it for the draws of
// that pass. A changed description is asked of the device once and remembered by its words, so the same change made
// again and again costs a comparison and takes no lock.
#pragma once

#include "Layers/Vulkan/Core/state_words.h"

#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace xray::render
{
// Device: `defaults(desc)` fills the description of no state, `make(desc)` returns the object for one. The device keeps
// every object it made, so a pointer to one is good until the device goes.
template <class State, class Desc, class Device>
class EditedState
{
public:
    // Nothing is known of what the context has.
    void forget()
    {
        own = nullptr;
        current = nullptr;
        loaded = false;
        changed = false;
        unbound = true;
    }

    // The device goes, and its objects with it.
    void lose()
    {
        forget();
        known = {};
    }

    // The state of a pass. What was changed over the one before it is dropped.
    void set(State* state)
    {
        own = state;
        if (state == current && !changed)
            return;
        unbound |= state != current;
        current = state;
        loaded = false;
        changed = false;
    }

    // What the next draw has, to be changed through put().
    Desc& desc()
    {
        if (!loaded)
        {
            edited = described(current);
            loaded = true;
        }
        return edited;
    }

    // What the pass itself says, for a change that ends.
    Desc own_desc() const { return described(own); }

    template <class Value>
    void put(Value& field, const std::type_identity_t<Value>& value)
    {
        if (field == value)
            return;
        field = value;
        changed = true;
    }

    // The object goes to the context again: something that is bound with it is another.
    void touch() { unbound = true; }

    // The object of the next draw. False when the context has it.
    bool take(State*& state)
    {
        if (changed)
        {
            changed = false;
            State* const made = find();
            unbound |= made != current;
            current = made;
        }
        state = current;
        return std::exchange(unbound, false);
    }

private:
    using Words = decltype(gvk::WordsOf(std::declval<const Desc&>()));
    struct Known
    {
        Words words{};
        State* state = nullptr;
    };

    static Desc described(State* state)
    {
        Desc desc{};
        if (state)
            state->GetDesc(&desc);
        else
            Device::defaults(desc);
        return desc;
    }

    State* find()
    {
        const Words words = gvk::WordsOf(edited);
        std::uint64_t mixed = 0;
        for (const std::uint32_t word : words)
            mixed = (mixed ^ word) * 0x9E3779B97F4A7C15ull;
        Known& place = known[mixed >> (64 - kKnownBits)];
        if (!place.state || place.words != words)
            place = {words, Device::make(edited)};
        return place.state;
    }

    static constexpr std::uint32_t kKnownBits = 5;

    State* own = nullptr;
    State* current = nullptr;
    Desc edited{};
    bool loaded = false;  // `edited` describes what the next draw has
    bool changed = false; // and differs from `current`
    bool unbound = true;  // the context has not got `current`
    std::array<Known, 1u << kKnownBits> known{};
};
} // namespace xray::render
