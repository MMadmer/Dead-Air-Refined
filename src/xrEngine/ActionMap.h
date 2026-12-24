// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which action a key runs in each context. It is worked out when a key is given or taken and only read otherwise: every
// event asks for it, and the scripts of a frame do.
#pragma once

#include "xrEngine/xr_level_controller.h"

#include <array>
#include <span>

class ActionMap
{
public:
    ActionMap() { Build({}); }

    // Of two actions with one key in one context the first runs. One of the network game is run by none.
    void Build(std::span<const key_binding> bindings);

    // kNOTBINDED for a key without an action there and for what is no key.
    EGameActions Of(int key, EKeyContext context) const;

private:
    std::array<std::array<EGameActions, XR_CONTROLLER_AXIS_MAX>, static_cast<size_t>(EKeyContext::Count)> m_actions;
};
