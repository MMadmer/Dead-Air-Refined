// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Library.h"

#include "Names.h"

#include <dlfcn.h>

namespace Platform
{
Library::Library(pcstr name) : m_handle(dlopen(name_on_disk(name).c_str(), RTLD_NOW | RTLD_LOCAL)) {}

Library::~Library()
{
    if (m_handle)
        dlclose(m_handle);
}

void* Library::find_symbol(pcstr name) const { return m_handle ? dlsym(m_handle, name) : nullptr; }
} // namespace Platform
