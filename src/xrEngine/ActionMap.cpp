// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrEngine/ActionMap.h"

void ActionMap::Build(std::span<const key_binding> bindings)
{
    for (auto& of_keys : m_actions)
        of_keys.fill(kNOTBINDED);

    for (const key_binding& binding : bindings)
    {
        if (binding.m_action->retired)
            continue;
        auto& of_keys = m_actions[static_cast<size_t>(binding.m_action->key_context)];
        for (const keyboard_key* key : binding.m_keyboard)
        {
            if (key && of_keys[key->dik] == kNOTBINDED)
                of_keys[key->dik] = binding.m_action->id;
        }
    }
}

EGameActions ActionMap::Of(int key, EKeyContext context) const
{
    const size_t row = static_cast<size_t>(context);
    if (row >= m_actions.size() || key < 0 || key >= XR_CONTROLLER_AXIS_MAX)
        return kNOTBINDED;
    return m_actions[row][key];
}
