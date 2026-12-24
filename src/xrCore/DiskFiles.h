// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Platform/File.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <filesystem>
#include <string>
#include <string_view>

// The files of the disk the engine reaches by their paths, beside the index of its file system. Its names are lower case
// more often than not, and mean the files they would mean on a disk that does not tell names by case.

// What a path of the engine is called on the disk. Where names have no case it is the path itself; elsewhere every part
// of it that is not there as it is written is looked for in its folder, and what is nowhere stays as it is.
class DiskName
{
    pcstr m_path;
    std::string m_found;

public:
    DiskName(pcstr path) : m_path(path)
    {
        if constexpr (Platform::kNamesHaveCase)
            find();
    }
    DiskName(const DiskName&) = delete;
    DiskName& operator=(const DiskName&) = delete;

    operator pcstr() const { return m_path; }

private:
    void find();
};

// The same for the standard library's own functions.
[[nodiscard]] inline std::filesystem::path DiskPath(pcstr path) { return Platform::native_path(DiskName(path)); }

// The last part of a path of the engine, and that without its extension.
[[nodiscard]] constexpr std::string_view LastName(std::string_view path)
{
    const size_t end = path.find_last_of("\\/");
    return end == path.npos ? path : path.substr(end + 1);
}
[[nodiscard]] constexpr std::string_view LastNameStem(std::string_view path)
{
    const std::string_view name = LastName(path);
    const size_t dot = name.rfind('.');
    return dot ? name.substr(0, dot) : name;
}

enum class DiskRead
{
    Done,
    Missing,
    TooLarge,
};
// A whole file of at most `limit` bytes; `out` is empty unless it is read.
DiskRead ReadDiskFile(pcstr path, xr_string& out, u64 limit = ~u64(0));
DiskRead ReadDiskFile(pcstr path, xr_vector<u8>& out, u64 limit = ~u64(0));
