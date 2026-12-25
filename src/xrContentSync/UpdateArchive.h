// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The archive of an update: a ZIP of a version's files with a manifest of what each of them hashes to
// (docs/dead-air/AUTO_UPDATE.md, "Archive manifest"). The game reads one by range and writes one of what differs; the updater
// unpacks one from the disk.

#include "RangeStore.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace UpdateArchive
{
inline constexpr char ManifestName[] = "update-manifest.txt";
// What an updater takes: a release with more is not one it can install.
inline constexpr std::size_t MaximumFiles = 1024;
inline constexpr std::uint64_t MaximumExpandedBytes = 1024ull * 1024 * 1024;

inline constexpr std::uint32_t SignatureLocal = 0x04034b50;
inline constexpr std::uint32_t SignatureCentral = 0x02014b50;
inline constexpr std::uint32_t SignatureEnd = 0x06054b50;
inline constexpr std::uint32_t LocalHeaderBytes = 30;

// A path of an archive: relative, with `/` between its parts, and nothing that leads out of the folder it is unpacked into.
bool SafePath(std::string_view path);
std::filesystem::path PathOf(std::string_view utf8);
std::string NameOf(const std::filesystem::path& path);

// A record, as the directory of the archive says it.
struct Entry
{
    std::string name;
    std::uint64_t header{}; // where its local record starts
    std::uint64_t end{};    // where the record after it starts
    std::uint64_t packed{};
    std::uint64_t size{};
    std::uint32_t crc{};
    std::uint16_t method{};
    std::uint16_t flags{};
    std::uint16_t time{};
    std::uint16_t date{};

    bool Folder() const { return name.ends_with('/'); }
};

// Bytes of the archive; false says why in `error`.
using Take = std::function<bool(ByteRange range, std::vector<std::uint8_t>& bytes, std::string& error)>;
// The records in the order they lie in. One that is encrypted or packed some way of its own is refused, and so is a name that is
// there twice.
bool ReadDirectory(std::uint64_t size, const Take& take, std::vector<Entry>& entries, std::string& error);
// Where the bytes of a record begin, counted from its local header.
std::uint64_t DataStart(const std::uint8_t* localHeader);

struct Row
{
    std::string sha256;
    std::uint64_t size{};
    std::string path;
};

struct Manifest
{
    std::string version;
    std::string base; // of a patch: the version it was made against. What it leaves out the installation has to hold.
    std::vector<Row> files;
    std::string rows; // the text of `files` as it is

    bool Patch() const { return !base.empty(); }
};

bool ParseManifest(std::string_view text, Manifest& manifest, std::string& error);

// Unpacks the whole archive into `folder` and says what files came, by the name the system knows them under (ContentFiles::Key).
bool Unpack(const std::filesystem::path& archive, const std::filesystem::path& folder, std::set<std::string>& files, std::string& error);
} // namespace UpdateArchive
