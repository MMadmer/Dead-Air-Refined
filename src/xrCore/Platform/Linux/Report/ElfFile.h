// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <elf.h>

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace Report
{
// A program or a library on the disk: what its linker says of it. Everything it holds is read as something that may be broken.
class Elf
{
public:
    explicit Elf(const std::filesystem::path& path);
    ~Elf();
    Elf(const Elf&) = delete;
    Elf& operator=(const Elf&) = delete;

    // The note that tells one build from another, in hexadecimal digits; empty without one.
    [[nodiscard]] std::string build_id() const;
    // The function a place counted from the start of the image lies in, empty when none is named.
    [[nodiscard]] std::string function_at(u64 place, u64& offset);

private:
    struct Function
    {
        u64 from, size;
        const char* name;
    };

    std::span<const std::byte> m_file;
    std::vector<Function> m_functions; // by their places
    bool m_functions_read{};

    template <typename Type>
    std::span<const Type> read(u64 at, u64 count) const;
    std::span<const Elf64_Shdr> sections() const;
    void read_functions();
};
} // namespace Report
