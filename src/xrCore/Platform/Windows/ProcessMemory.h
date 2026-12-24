// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Platform/Memory.h"

#include <windows.h>

namespace Platform
{
// Of another process: zeros of one that has ended.
AddressSpace address_space_of(HANDLE process);
MemoryUse memory_use_of(HANDLE process);
} // namespace Platform
