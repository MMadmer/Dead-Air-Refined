// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <algorithm>
#include <compare>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// What the engine asks the system of files beside the standard library.
//
// A name of the engine is written with `\\` or `/` and in the text page of the game (Windows: the system's narrow one).
// Where the disk tells names by their case, a name goes to it as it is: DiskFiles.h finds the one that is meant.
namespace Platform
{
#ifdef _WIN32
constexpr bool kNamesHaveCase = false;
#else
constexpr bool kNamesHaveCase = true;
#endif

struct FileInfo
{
    u64 size{};
    s64 modified{}; // seconds since 1970
    bool folder{};
};

// Of what a name leads to: nothing for a link that leads nowhere.
[[nodiscard]] std::optional<FileInfo> file_info(pcstr path);
// Whether the name is taken, by a link that leads nowhere as well. What cannot be told is taken.
[[nodiscard]] bool name_exists(pcstr path);
// The name for the standard library's own functions.
[[nodiscard]] std::filesystem::path native_path(pcstr path);
// The other way. Empty for what the engine's text page cannot say.
[[nodiscard]] std::string engine_name(const std::filesystem::path& path);

struct FolderEntry
{
    std::string name;
    u64 size{};
    s64 modified{};
    bool folder{};
    bool hidden{};
    bool system{}; // of the system's own, as Windows marks it
};
// The order of the names in a folder: the case of Latin letters counts only between names that differ in nothing else.
[[nodiscard]] inline bool name_before(const std::string_view a, const std::string_view b)
{
    const auto upper = [](const char c) { return static_cast<u8>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c); };
    const auto order = std::lexicographical_compare_three_way(a.begin(), a.end(), b.begin(), b.end(),
        [&](const char x, const char y) { return upper(x) <=> upper(y); });
    return order == 0 ? a < b : order < 0;
}
// What lies in a folder, in that order; nothing for a folder that cannot be read. The path may end with a delimiter. A name
// the text page cannot say is left out: nothing could open the file by it.
[[nodiscard]] std::vector<FolderEntry> folder_entries(pcstr folder);

// Marked by the system as hidden or as its own, or a link to another place.
[[nodiscard]] bool set_apart(const std::filesystem::path& path);

// True when the folder is there afterwards; the one it lies in has to exist.
bool make_folder(pcstr path);
// A file that another program holds for a moment - a scanner, an indexer - is tried again for a quarter of a second, here, in
// `rename` and in `flush_to_disk`. (Windows keeps a file marked read only, and refuses at once to give its name away.)
bool remove_file(pcstr path);
bool remove_empty_folder(pcstr path);
// With everything in it, whatever is marked read only. A link in it, or `path` itself when it is one, goes as a link: what
// it leads to stays.
void remove_folder(pcstr path);
// Gives a file or a folder another name on the same disk, in one step. With `replace` a file of that name gives way. It does
// not wait for the disk: after a power cut the old name may be there again.
[[nodiscard]] std::error_code rename(pcstr from, pcstr to, bool replace);
[[nodiscard]] std::error_code set_modified(pcstr path, s64 seconds);

// The whole path from the root, with `.` and `..` worked out; empty when there is none. Asks the disk nothing.
[[nodiscard]] std::string full_path(pcstr path);
// How much of a whole path is the root of a disk, `C:\\` or `\\`; 0 for one that lies on no disk of this computer.
[[nodiscard]] size_t root_length(std::string_view full);
// Where a file or a folder really lies, through every link; empty when it is not there.
[[nodiscard]] std::string real_path(pcstr path);

// std::fopen that others may read and write beside, and that a program started meanwhile does not inherit.
[[nodiscard]] std::FILE* open_file(pcstr path, pcstr mode);
[[nodiscard]] std::optional<u64> file_size(std::FILE* file);
[[nodiscard]] bool seek_file(std::FILE* file, u64 position);
[[nodiscard]] u64 tell_file(std::FILE* file);
// Down to the disk.
[[nodiscard]] bool flush_file(std::FILE* file);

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
[[nodiscard]] inline std::error_code replace_file(const std::filesystem::path& path, Bytes bytes, bool durable)
{
    return replace_file(path, std::span(&bytes, 1), durable);
}
[[nodiscard]] inline std::error_code replace_file(pcstr path, std::span<const Bytes> parts, bool durable)
{
    return replace_file(native_path(path), parts, durable);
}
[[nodiscard]] inline std::error_code replace_file(pcstr path, Bytes bytes, bool durable)
{
    return replace_file(native_path(path), bytes, durable);
}

// Asks for these parts of mapped files, all of them at once: they are read from the disk into the system's file cache, and
// who touches them then waits for no disk. What is there already costs next to nothing, what has no room is left out. The
// caller may wait for the disk.
void fetch_mapped_pages(std::span<const Bytes> parts);

// Lets the pages of a mapped file go out of the process; they stay in the system's file cache. A tenth of a second for every
// gigabyte that was read. Addresses nothing lies at any more are passed over.
void forget_mapped_pages(const u8* data, size_t size);

// Has the system's file cache let go of a file nobody has open or mapped, so that who reads it next waits for the disk: a
// measurement of a cold start begins with it.
void forget_cached_file(pcstr path);

// Puts a written file on the disk and waits for it.
bool flush_to_disk(pcstr path);
// Asks for the same. A thread of its own waits for the disk, the caller does not.
void flush_behind(pcstr path);
} // namespace Platform
