// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rest of what a file system knows and does, which only scripts ask for (`lfs`). Names are those of File.h, errors are
// those of `errno`.
#pragma once

#include "xrCore/xr_types.h"

#include <cstdio>
#include <expected>
#include <filesystem>
#include <system_error>

namespace Platform
{
struct FileDetails
{
    std::filesystem::file_type type{};
    u32 permissions{}; // rwxrwxrwx
    u64 device{};
    u64 inode{};
    u64 links{};
    u64 owner{};
    u64 group{};
    u64 special_device{};
    s64 accessed{}; // seconds since 1970, as the next two
    s64 modified{};
    s64 changed{};
    u64 size{};
};

// With `of_link` a link is told of itself, not of what it leads to.
[[nodiscard]] std::expected<FileDetails, std::error_code> file_details(pcstr path, bool of_link);
[[nodiscard]] std::error_code set_times(pcstr path, s64 accessed, s64 modified);

enum class PartLock : u8
{
    None,
    Shared,
    Alone,
};
// A part of an open file, for other programs; a length of 0 is the whole file. It waits for nobody.
[[nodiscard]] std::error_code lock_part(std::FILE* file, PartLock lock, s64 begin, s64 length);

// Whether the ends of lines are turned into those of the system from here on; the answer is how it was.
[[nodiscard]] std::expected<bool, std::error_code> set_text_mode(std::FILE* file, bool text);

// Opens or makes a file no other program can open this way until it is closed.
[[nodiscard]] std::expected<std::FILE*, std::error_code> open_alone(pcstr path);
} // namespace Platform
