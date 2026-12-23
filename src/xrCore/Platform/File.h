// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <optional>
#include <system_error>
#include <utility>

// What the engine asks the system of files beside the standard library.
namespace Platform
{
struct FileInfo
{
    u64 size{};
    s64 modified{}; // seconds since 1970
    bool folder{};
};

[[nodiscard]] std::optional<FileInfo> file_info(pcstr path);

// A whole file in memory, read only. A file that could not be opened is `false`; an empty one is there and holds nothing.
class FileMapping
{
public:
    FileMapping() = default;
    explicit FileMapping(pcstr path);
    ~FileMapping();

    FileMapping(FileMapping&& other) noexcept
        : m_data(std::exchange(other.m_data, nullptr)), m_size(std::exchange(other.m_size, 0)), m_open(std::exchange(other.m_open, false))
    {
    }
    FileMapping& operator=(FileMapping&& other) noexcept
    {
        std::swap(m_data, other.m_data);
        std::swap(m_size, other.m_size);
        std::swap(m_open, other.m_open);
        return *this;
    }

    [[nodiscard]] explicit operator bool() const { return m_open; }
    [[nodiscard]] const u8* data() const { return m_data; }
    [[nodiscard]] size_t size() const { return m_size; }

private:
    const u8* m_data{};
    size_t m_size{};
    bool m_open{};
};

// Puts a file of these bytes in the place of `path` in one step, making the folders on the way: a reader finds the file
// of before or the new one, never a part. A file that holds these bytes already is not touched. With `durable` the bytes
// are on the disk before the name is theirs, so a power cut keeps the promise too.
[[nodiscard]] std::error_code replace_file(pcstr path, const void* data, size_t size, bool durable);
} // namespace Platform
