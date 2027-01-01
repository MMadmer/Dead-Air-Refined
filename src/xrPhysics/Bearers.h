// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"

#include <algorithm>

// Who keeps a body from falling by a power of his own: an anomaly, the will of a burer, an engine, a scene. The body has
// its weight while there is nobody. Each of them is known by an address of his and lets go of his own hold alone.
class Bearers
{
    xr_vector<const void*> m_all;

public:
    void set(const void* who, bool bears)
    {
        const auto found = std::find(m_all.begin(), m_all.end(), who);
        if (bears && found == m_all.end())
            m_all.push_back(who);
        else if (!bears && found != m_all.end())
            m_all.erase(found);
    }
    void clear() { m_all.clear(); }
    [[nodiscard]] bool any() const { return !m_all.empty(); }
};
