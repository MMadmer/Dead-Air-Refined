// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <filesystem>
#include <optional>
#include <span>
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

using Bytes = std::span<const u8>;

[[nodiscard]] inline Bytes bytes_of(const void* data, size_t size) { return { static_cast<const u8*>(data), size }; }
[[nodiscard]] inline Bytes bytes_of(const auto& values)
{
    return bytes_of(std::data(values), std::size(values) * sizeof(*std::data(values)));
}

// Puts a file of these bytes, one part after another, in the place of `path` in one step, making the folders on the way:
// a reader finds the file of before or the new one, never a part. A file that holds these bytes already is not touched.
// With `durable` the bytes are on the disk before the name is theirs, so a power cut keeps the promise too.
// (A file that another program holds and lets nobody rename over is written where it lies.)
[[nodiscard]] std::error_code replace_file(const std::filesystem::path& path, std::span<const Bytes> parts, bool durable);
[[nodiscard]] std::error_code replace_file(pcstr path, std::span<const Bytes> parts, bool durable);
[[nodiscard]] inline std::error_code replace_file(const auto& path, Bytes bytes, bool durable)
{
    return replace_file(path, std::span(&bytes, 1), durable);
}

// Asks the system to put a written file on the disk now. A thread of its own waits for the disk, the caller does not.
void flush_behind(pcstr path);
} // namespace Platform
