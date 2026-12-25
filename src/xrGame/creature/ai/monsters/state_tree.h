// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The states of a monster as data: which state stands under which id below which. The states of one monster lie in one
// block of memory, in the order of the tree.
#pragma once

#include <memory>
#include <new>
#include <span>

class CBaseMonster;
class CState;

struct StateNode
{
    using Tree = std::span<const StateNode> (*)();

    u32 id;
    u32 size;
    u32 alignment;
    CState* (*make)(void* place, CBaseMonster* monster);
    Tree below;
};

template <class State>
constexpr StateNode state_node(u32 id, StateNode::Tree below = &State::tree)
{
    static_assert(alignof(State) <= 16, "the block of a tree is aligned to 16 bytes");
    return {id, sizeof(State), alignof(State),
        [](void* place, CBaseMonster* monster) -> CState* { return new (place) State(monster); }, below};
}

struct StateChild
{
    u32 id;
    CState* state;
};

class StateTree
{
    struct Free
    {
        void operator()(u8* memory) const { xr_free(memory); }
    };

    std::unique_ptr<u8, Free> m_memory;
    xr_vector<CState*> m_states;

    std::span<const StateChild> make(std::span<const StateNode> nodes, CBaseMonster* monster, size_t& used);

public:
    StateTree() = default;
    StateTree(const StateTree&) = delete;
    StateTree& operator=(const StateTree&) = delete;
    ~StateTree();

    // Makes the states below `root`, and all below them; once.
    void make(CState& root, std::span<const StateNode> nodes);
};
