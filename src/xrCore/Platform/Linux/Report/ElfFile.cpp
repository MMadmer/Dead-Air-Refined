// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ElfFile.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <cxxabi.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Report
{
Elf::Elf(const std::filesystem::path& path)
{
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return;
    struct stat about{};
    if (!fstat(file, &about) && about.st_size >= static_cast<off_t>(sizeof(Elf64_Ehdr)))
    {
        const auto size = static_cast<size_t>(about.st_size);
        void* const bytes = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
        if (bytes != MAP_FAILED)
            m_file = {static_cast<const std::byte*>(bytes), size};
    }
    close(file);
    if (!m_file.empty() && (std::memcmp(m_file.data(), ELFMAG, SELFMAG) != 0 || static_cast<u8>(m_file[EI_CLASS]) != ELFCLASS64))
    {
        munmap(const_cast<std::byte*>(m_file.data()), m_file.size());
        m_file = {};
    }
}

Elf::~Elf()
{
    if (!m_file.empty())
        munmap(const_cast<std::byte*>(m_file.data()), m_file.size());
}

template <typename Type>
std::span<const Type> Elf::read(const u64 at, const u64 count) const
{
    if (at > m_file.size() || at % alignof(Type) || count > (m_file.size() - at) / sizeof(Type))
        return {};
    return {reinterpret_cast<const Type*>(m_file.data() + at), static_cast<size_t>(count)};
}

std::span<const Elf64_Shdr> Elf::sections() const
{
    const auto header = read<Elf64_Ehdr>(0, 1);
    return header.empty() || header[0].e_shentsize != sizeof(Elf64_Shdr) ? std::span<const Elf64_Shdr>() :
                                                                         read<Elf64_Shdr>(header[0].e_shoff, header[0].e_shnum);
}

std::string Elf::build_id() const
{
    const auto header = read<Elf64_Ehdr>(0, 1);
    if (header.empty() || header[0].e_phentsize != sizeof(Elf64_Phdr))
        return {};
    for (const Elf64_Phdr& segment : read<Elf64_Phdr>(header[0].e_phoff, header[0].e_phnum))
    {
        if (segment.p_type != PT_NOTE)
            continue;
        const auto whole = [](const u64 size) { return (size + 3) & ~u64{3}; };
        for (u64 at = segment.p_offset; at < segment.p_offset + segment.p_filesz;)
        {
            const auto note = read<Elf64_Nhdr>(at, 1);
            if (note.empty())
                break;
            const u64 name = at + sizeof(Elf64_Nhdr), value = name + whole(note[0].n_namesz);
            const auto maker = read<char>(name, note[0].n_namesz);
            const auto digits = read<u8>(value, note[0].n_descsz);
            if (note[0].n_type == NT_GNU_BUILD_ID && maker.size() == 4 && !std::memcmp(maker.data(), "GNU", 4))
            {
                std::string text;
                for (const u8 digit : digits)
                    for (const u32 half : {digit >> 4, digit & 15})
                        text += "0123456789abcdef"[half];
                return text;
            }
            at = value + whole(note[0].n_descsz);
        }
    }
    return {};
}

void Elf::read_functions()
{
    m_functions_read = true;
    const auto all = sections();
    // A stripped program keeps the table of what others may call.
    for (const u32 kind : {SHT_SYMTAB, SHT_DYNSYM})
    {
        const auto table = std::ranges::find(all, kind, &Elf64_Shdr::sh_type);
        if (table == all.end() || table->sh_link >= all.size())
            continue;
        const Elf64_Shdr& texts = all[table->sh_link];
        const auto names = read<char>(texts.sh_offset, texts.sh_size);
        if (names.empty() || names.back())
            continue;
        for (const Elf64_Sym& symbol : read<Elf64_Sym>(table->sh_offset, table->sh_size / sizeof(Elf64_Sym)))
            if (ELF64_ST_TYPE(symbol.st_info) == STT_FUNC && symbol.st_shndx != SHN_UNDEF && symbol.st_name < names.size())
                m_functions.push_back({symbol.st_value, symbol.st_size, names.data() + symbol.st_name});
        break;
    }
    std::ranges::sort(m_functions, {}, &Function::from);
}

std::string Elf::function_at(const u64 place, u64& offset)
{
    if (!m_functions_read)
        read_functions();
    auto found = std::ranges::upper_bound(m_functions, place, {}, &Function::from);
    if (found == m_functions.begin() || place - (--found)->from >= found->size)
        return {};
    offset = place - found->from;
    char* const plain = abi::__cxa_demangle(found->name, nullptr, nullptr, nullptr);
    std::string name = plain ? plain : found->name;
    std::free(plain);
    return name;
}
} // namespace Report
