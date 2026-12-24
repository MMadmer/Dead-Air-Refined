// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Library.h"

#include <windows.h>

#include <cstring>

namespace Platform
{
Library::Library(pcstr name)
    : m_handle(strpbrk(name, "\\/") ? LoadLibraryExA(name, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) :
                                      LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
{
}

Library::~Library()
{
    if (m_handle)
        FreeLibrary(static_cast<HMODULE>(m_handle));
}

void* Library::find_symbol(pcstr name) const
{
    return m_handle ? reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(m_handle), name)) : nullptr;
}
} // namespace Platform
