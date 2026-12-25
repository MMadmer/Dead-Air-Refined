// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_tree.h"

namespace
{
size_t take(size_t& used, size_t size, size_t alignment)
{
    const size_t place = (used + alignment - 1) / alignment * alignment;
    used = place + size;
    return place;
}

size_t memory_of(std::span<const StateNode> nodes, size_t used)
{
    take(used, nodes.size() * sizeof(StateChild), alignof(StateChild));
    for (const StateNode& node : nodes)
    {
        take(used, node.size, node.alignment);
        used = memory_of(node.below(), used);
    }
    return used;
}
} // namespace

StateTree::~StateTree()
{
    for (CState* state : m_states)
        state->~CState();
}

std::span<const StateChild> StateTree::make(std::span<const StateNode> nodes, CBaseMonster* monster, size_t& used)
{
    u8* const memory = m_memory.get();
    const auto children =
        reinterpret_cast<StateChild*>(memory + take(used, nodes.size() * sizeof(StateChild), alignof(StateChild)));
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        const StateNode& node = nodes[i];
        CState* const state = node.make(memory + take(used, node.size, node.alignment), monster);
        m_states.push_back(state);
        new (children + i) StateChild{node.id, state};
        state->m_children = make(node.below(), monster, used);
    }
    return {children, nodes.size()};
}

void StateTree::make(CState& root, std::span<const StateNode> nodes)
{
    VERIFY(!m_memory);
    m_memory.reset(static_cast<u8*>(xr_malloc(memory_of(nodes, 0))));
    size_t used = 0;
    root.m_children = make(nodes, root.object, used);
}
