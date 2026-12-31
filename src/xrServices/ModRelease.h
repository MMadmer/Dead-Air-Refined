// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The release side of the XMS module update contract (docs/dead-air/MOD_UPDATES.md, section 2):
// the descriptor and file index grammars, version ordering, and the sink that turns a stretch of
// package bytes back into a verified file. No network and no engine state, so every rule here
// can be exercised on its own.

#include <algorithm>
#include <compare>
#include <filesystem>
#include <memory>
#include <string_view>

namespace ModRelease
{
inline constexpr u32 SupportedSchema = 1;
inline constexpr u32 SupportedIndexVersion = 1;
inline constexpr size_t MaximumDescriptorBytes = 64 * 1024;
inline constexpr size_t MaximumIndexBytes = 64 * 1024 * 1024;
inline constexpr size_t MaximumPackages = 64;

struct Version
{
    u32 parts[4]{};
    bool valid{};

    std::strong_ordering operator<=>(const Version& other) const
    {
        // an unparseable version is older than every real one
        if (valid != other.valid)
            return valid <=> other.valid;
        return std::lexicographical_compare_three_way(
            std::begin(parts), std::end(parts), std::begin(other.parts), std::end(other.parts));
    }
    bool operator==(const Version& other) const { return (*this <=> other) == 0; }
};

// Whether a release may be of this module: a module's id that names a folder too, which what is fetched of it lies in.
bool ValidModuleId(std::string_view id);

// One to four dot-separated numbers; whatever follows the numeric part is ignored.
Version ParseVersion(std::string_view text);

struct Asset
{
    xr_string name;
    xr_string sha256; // lowercase hex
    u64 size{};
};

// A file of the release named by the card: its path in the index, size and SHA-256.
struct FileRef
{
    xr_string path;
    xr_string sha256;
    u64 size{};
    bool present{};
};

// A text of the card in UTF-8: as the author wrote it (`name`), and by the folders of the languages it is translated to
// (`name@eng`).
struct Text
{
    xr_string plain;
    xr_vector<std::pair<xr_string, xr_string>> translated;
};

// [card] (docs/dead-air/MOD_CATALOG.md 4): what the Mod Browser shows, the module's own
// manifest with every string table id resolved. Text is UTF-8 as the author wrote it.
struct Card
{
    bool present{};
    Text name, author, description;
    xr_string website;
    // by XMS::LinkKind; GitHub is the release's own repository and is not a key of the card
    xr_string links[7];
    // the module's code works with the network (MOD_CATALOG 10.4)
    bool network{};
    xr_string mode; // "plain", "new <id>" or "mode <id>"
    Text modeTitle;
    xr_vector<xr_string> tags; // MOD_CATALOG 6.2, unknown words dropped
    FileRef thumbnail;
    FileRef manifest;
};

struct Descriptor
{
    u32 schema{};
    xr_string id;
    xr_string version;
    xr_string requiresGame;
    u64 files{};    // 0 = not declared
    u64 unpacked{}; // 0 = not declared
    Asset index;
    xr_vector<Asset> packages;
    Asset updatePack; // without a name when the release has none
    Card card;

    u64 PackageBytes() const;
};

// The tag vocabulary of MOD_CATALOG 6.2, in its order.
const xr_vector<xr_string>& TagVocabulary();

// False with a reason when the text is not a usable descriptor. A schema above SupportedSchema
// still parses, with id and version only: what to do about it is the caller's decision, and
// nobody can validate the rest of a format that does not exist yet.
bool ParseDescriptor(std::string_view text, Descriptor& out, xr_string& error);

// The path rules of 2.2: relative to the module folder, forward slashes only.
bool SafeRelativePath(std::string_view path);

struct FileEntry
{
    xr_string path;
    xr_string sha256;
    u64 size{};
    u64 offset{}; // first byte of the stored data inside the package
    u64 packed{}; // length of that data
    u32 package{}; // index into Descriptor::packages
    bool deflated{};
};

struct FileIndex
{
    xr_vector<FileEntry> files;
    u64 unpacked{};
};

// Parses an index against the descriptor that named it: every `pack` has to be one of its
// packages, every `file` has to lie inside the package it points into, and the totals have to
// be the ones the descriptor declared.
bool ParseFileIndex(std::string_view text, const Descriptor& descriptor, FileIndex& out, xr_string& error);

// [module] id and version of a manifest on disk.
bool ReadManifestIdentity(const std::filesystem::path& manifest, xr_string& id, xr_string& version);

// The content policy of the mod catalog (MOD_CATALOG 8): a path a catalog module may hold, and
// a file on disk whose first bytes are not a program or a container.
bool CatalogPathAllowed(std::string_view path, xr_string& why);
bool CatalogFileAllowed(const std::filesystem::path& file, xr_string& why);
}
