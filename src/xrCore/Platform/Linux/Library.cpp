// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/Program.h"

#include "Names.h"

#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>

#include <utility>

namespace Platform
{
namespace
{
// What the loader knows of a library.
const link_map* loaded(void* handle)
{
    link_map* map{};
    return handle && !dlinfo(handle, RTLD_DI_LINKMAP, &map) ? map : nullptr;
}
} // namespace

Library::Library(pcstr name) : m_handle(dlopen(name_on_disk(name).c_str(), RTLD_NOW | RTLD_LOCAL)) {}

Library Library::beside_program(pcstr name)
{
    return Library(dlopen((program_folder() / name_on_disk(name)).c_str(), RTLD_NOW | RTLD_LOCAL));
}

Library::~Library()
{
    if (m_handle)
        dlclose(m_handle);
}

void* Library::find_symbol(pcstr name) const { return m_handle ? dlsym(m_handle, name) : nullptr; }

void Library::stay_loaded() const
{
    if (const link_map* map = loaded(m_handle))
        dlopen(map->l_name, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
}

LoadedFile file_of(const void* address)
{
    Dl_info info{};
    if (!address || !dladdr(address, &info) || !info.dli_fname)
        return {};
    return { info.dli_fname, reinterpret_cast<uintptr_t>(info.dli_fbase) };
}

u32 Library::redirect_calls(pcstr /*of*/, const std::function<void*(pcstr)>& chosen) const
{
    const link_map* map = loaded(m_handle);
    if (!map)
        return 0;
    // The loader has put the library's own address into these entries.
    const ElfW(Sym)* symbols{};
    const char* names{};
    std::pair<const ElfW(Rela)*, size_t> tables[2]{}; // the functions called through the table of calls, and all else
    for (const ElfW(Dyn)* entry = map->l_ld; entry->d_tag != DT_NULL; ++entry)
    {
        const void* const at = reinterpret_cast<const void*>(entry->d_un.d_ptr);
        switch (entry->d_tag)
        {
        case DT_SYMTAB: symbols = static_cast<const ElfW(Sym)*>(at); break;
        case DT_STRTAB: names = static_cast<const char*>(at); break;
        case DT_JMPREL: tables[0].first = static_cast<const ElfW(Rela)*>(at); break;
        case DT_PLTRELSZ: tables[0].second = entry->d_un.d_val / sizeof(ElfW(Rela)); break;
        case DT_RELA: tables[1].first = static_cast<const ElfW(Rela)*>(at); break;
        case DT_RELASZ: tables[1].second = entry->d_un.d_val / sizeof(ElfW(Rela)); break;
        }
    }
    if (!symbols || !names)
        return 0;
    const auto page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
    u32 redirected = 0;
    for (const auto& [first, count] : tables)
    {
        for (size_t i = 0; first && i < count; ++i)
        {
            const auto kind = ELF64_R_TYPE(first[i].r_info);
            if (kind != R_X86_64_JUMP_SLOT && kind != R_X86_64_GLOB_DAT)
                continue;
            const ElfW(Sym)& symbol = symbols[ELF64_R_SYM(first[i].r_info)];
            if (symbol.st_shndx != SHN_UNDEF)
                continue; // the library's own
            void* const other = chosen(names + symbol.st_name);
            if (!other)
                continue;
            // The loader may have closed the table for writing. It is left open: nothing says what the page was before.
            const uintptr_t bound = map->l_addr + first[i].r_offset;
            if (mprotect(reinterpret_cast<void*>(bound & ~(page - 1)), page, PROT_READ | PROT_WRITE))
                continue;
            *reinterpret_cast<void**>(bound) = other;
            ++redirected;
        }
    }
    return redirected;
}
} // namespace Platform
