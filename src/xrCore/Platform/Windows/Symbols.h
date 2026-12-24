// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Threading/Lock.hpp"

namespace Platform
{
// dbghelp.dll serves one thread at a time: whoever calls it holds this.
inline Lock& symbols_lock()
{
    static constinit Lock s_lock;
    return s_lock;
}
} // namespace Platform
