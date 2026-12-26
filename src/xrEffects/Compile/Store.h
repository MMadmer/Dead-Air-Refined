// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is kept from tick to tick, of a particle or of an instance of the effect. An effect is looked at in rounds: each
// finds out what nobody reads and what never changes, and the next one leaves that out.
#pragma once

#include "xrEffects/Program/Value.h"

#include <string>
#include <utility>
#include <vector>

namespace effects
{
class Store
{
public:
    struct Entry
    {
        std::string name;
        Type type;
        u32 slot;
        bool needed = true;
        bool fixed = false;       // the same for all and for good:
        std::array<u32, 4> bits{}; // this
        bool now_needed = false, now_fixed = false; // what this round has found
    };

private:
    std::vector<Entry> m_entries;
    u32 m_slots = 0;
    u32 m_behind = 0; // slots of what turns out not to be needed
    bool m_grown = false;

public:
    static constexpr u32 behind = 1u << 14;

    void begin_round();
    // Whether the round found what the last one did: then its slots are for good.
    bool end_round();

    Entry* find(std::string_view name);
    Entry& declare(const std::string& name, Type type);
    Entry* at_slot(u32 slot);
    std::vector<Entry>& entries() { return m_entries; }
    // Numbers of what is kept.
    u32 slots() const { return m_slots; }
    // More of them, behind the others.
    u32 add_slots(u32 count) { return std::exchange(m_slots, m_slots + count); }
    Layout layout() const;
};
} // namespace effects
