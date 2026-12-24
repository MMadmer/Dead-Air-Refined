// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/Program.h"

#include <windows.h>

#include <cstring>

namespace Platform
{
Library::Library(pcstr name)
    : m_handle(strpbrk(name, "\\/") ? LoadLibraryExA(name, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) :
                                      LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
{
}

Library Library::beside_program(pcstr name)
{
    const std::filesystem::path file = program_folder() / name;
    return Library(static_cast<void*>(LoadLibraryExW(file.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)));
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

void Library::stay_loaded() const
{
    HMODULE pinned{};
    if (m_handle)
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            static_cast<LPCWSTR>(m_handle), &pinned);
}

LoadedFile file_of(const void* address)
{
    HMODULE file{};
    char path[MAX_PATH]{};
    if (!address || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCSTR>(address), &file) || !GetModuleFileNameA(file, path, MAX_PATH))
        return {};
    return { path, reinterpret_cast<uintptr_t>(file) };
}

u32 Library::redirect_calls(pcstr of, const std::function<void*(pcstr)>& chosen) const
{
    if (!m_handle)
        return 0;
    BYTE* const base = static_cast<BYTE*>(m_handle);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!imports.VirtualAddress)
        return 0;
    u32 redirected = 0;
    for (auto* from = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); from->Name; ++from)
    {
        if (_stricmp(reinterpret_cast<const char*>(base + from->Name), of) || !from->OriginalFirstThunk)
            continue;
        const auto* asked = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + from->OriginalFirstThunk);
        auto* bound = reinterpret_cast<IMAGE_THUNK_DATA*>(base + from->FirstThunk);
        for (; asked->u1.AddressOfData; ++asked, ++bound)
        {
            if (IMAGE_SNAP_BY_ORDINAL(asked->u1.Ordinal))
                continue;
            const auto* function = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + asked->u1.AddressOfData);
            void* const other = chosen(reinterpret_cast<const char*>(function->Name));
            if (!other)
                continue;
            DWORD protection = 0;
            if (!VirtualProtect(&bound->u1.Function, sizeof(bound->u1.Function), PAGE_READWRITE, &protection))
                continue;
            bound->u1.Function = reinterpret_cast<ULONG_PTR>(other);
            VirtualProtect(&bound->u1.Function, sizeof(bound->u1.Function), protection, &protection);
            ++redirected;
        }
    }
    return redirected;
}
} // namespace Platform
