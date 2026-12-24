// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the effects of one definition do with their particles: the action list of a .pe file or of particles.xr, made
// ready once when the definition is read and never changed after. Every effect of the definition runs it over a state
// of its own, a block of state_size() bytes.
#pragma once

#include "particle_actions.h"

#include <span>

namespace particles
{
struct ActionKind;

class EffectProgram
{
    struct Op
    {
        const ActionKind* kind;
        u32 record; // where its parameters are in the list
        u32 state;
        bool rotates;
    };

    xr_vector<std::byte> m_list;
    size_t m_list_size{};
    xr_vector<Op> m_ops;
    u32 m_state_size{};

public:
    // Reads a list: the number of actions, then each. False and why when the list is not whole or names an action the
    // game does not know; the actions before the fault are kept.
    bool load(std::span<const std::byte> list, string256& why);

    // The list as it was read.
    std::span<const std::byte> list() const { return {m_list.data(), m_list_size}; }
    u32 state_size() const { return m_state_size; }

    void start(std::byte* state) const;
    void place(std::byte* state, const Fmatrix& frame, const Fvector& velocity) const;
    void play(std::byte* state) const;
    void stop(std::byte* state) const;
    void run(std::byte* state, Step& step) const;
};
} // namespace particles
