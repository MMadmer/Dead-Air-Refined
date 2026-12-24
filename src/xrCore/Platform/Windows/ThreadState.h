// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Platform/Fault.h"

#include <windows.h>

namespace Platform
{
inline CONTEXT& context_of(ThreadState& state) { return reinterpret_cast<CONTEXT&>(state); }
inline const CONTEXT& context_of(const ThreadState& state) { return reinterpret_cast<const CONTEXT&>(state); }
inline ThreadState& state_of(CONTEXT& context) { return reinterpret_cast<ThreadState&>(context); }
inline EXCEPTION_POINTERS& exception_of(Fault& fault) { return reinterpret_cast<EXCEPTION_POINTERS&>(fault); }
inline const EXCEPTION_POINTERS& exception_of(const Fault& fault) { return reinterpret_cast<const EXCEPTION_POINTERS&>(fault); }
} // namespace Platform
