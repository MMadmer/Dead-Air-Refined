// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// An update of the game as what really differs, whatever version is installed.
//
// A release publishes one complete archive and, beside it, an update pack (UpdatePack.h). The
// archive's directory and its manifest, a few kilobytes at its end, say what every file must hash
// to; comparing them with the installation leaves the files that differ. For each of them the
// cheapest way is taken: patches from what is installed, one or a chain of them, the chunks the
// installation lacks, the file packed whole, or its record in the archive. What is made is checked
// against the manifest and written into a patch archive (schema /2, docs/dead-air/AUTO_UPDATE.md)
// that the installed updater applies like any other.
//
// Every byte fetched is kept in the cache (RangeStore.h), so a download goes on where it stopped,
// after a restart of the game as well.

#include "RangeStore.h"
#include "UpdatePack.h"

#include <map>
#include <memory>
#include <span>

class EngineUpdate
{
public:
    struct Asset
    {
        std::string name;
        std::wstring url;
        std::uint64_t size{};
        std::string sha256; // lowercase hex
    };

    struct Release
    {
        std::string version;
        Asset archive;
        Asset pack; // without a name when the release has none
        // Where an asset of another release lies; empty when there is no telling.
        std::function<std::wstring(const std::string& tag, const std::string& asset)> elsewhere;
    };

    // `cache` belongs to this release alone and is the caller's to remove.
    EngineUpdate(Release release, std::filesystem::path root, std::filesystem::path cache);
    ~EngineUpdate();

    // Compares the release with the installation and chooses the ways. False with a reason when the
    // archive cannot be read by range.
    bool Prepare(const std::atomic_bool& cancel, std::string& error);

    // What is still to be fetched, valid after Prepare.
    std::uint64_t DownloadBytes() const;
    std::size_t Differing() const;
    std::size_t Declared() const { return m_declared; }
    // How the differing files are made, for the log.
    std::string Describe() const;

    enum class Result
    {
        Done,
        Interrupted, // the network or the caller: a new call goes on from here
        Failed       // the files do not come out this way
    };

    // Fetches and writes the patch archive against the installed version. `digest` receives the
    // SHA-256 of the archive; `progress` counts the bytes fetched.
    Result Build(const std::string& installed, const std::filesystem::path& archive, std::string& digest,
        std::atomic<std::uint64_t>& progress, const std::atomic_bool& cancel, std::string& error);

    // The other way: the release's archive as it is, going on from whatever of it is here.
    std::uint64_t WholeBytes() const;
    bool FetchWhole(const std::filesystem::path& archive, std::atomic<std::uint64_t>& progress,
        const std::atomic_bool& cancel, std::string& error);

private:
    struct Entry;
    struct File;
    class Archive;

    bool ReadArchive(const std::atomic_bool& cancel, std::string& error);
    bool Take(ByteRange range, std::vector<std::uint8_t>& bytes, const std::atomic_bool& cancel, std::string& error);
    bool ReadPack(const std::atomic_bool& cancel, std::string& error);
    void Choose(File& file, const std::atomic_bool& cancel);
    RangeStore* Store(std::uint32_t source) const;
    std::uint64_t Cost(const UpdatePack::Record& record) const;

    struct Need
    {
        RangeStore* store{};
        ByteRange range;
    };
    // The bytes the ways chosen for the files read.
    std::vector<Need> Needs(const File& file) const;
    std::vector<Need> Needs(std::span<const File> files) const;
    // Fetches what the files need. A way whose pack is no longer published is chosen anew.
    bool FetchFor(std::span<File> files, std::atomic<std::uint64_t>& progress, const std::atomic_bool& cancel,
        std::string& error);
    bool Fetch(const std::vector<Need>& needs, std::atomic<std::uint64_t>& progress, const std::atomic_bool& cancel,
        std::string& error);

    bool Write(const File& file, Archive& archive, std::string& error) const;
    bool WriteRecord(const File& file, Archive& archive, std::string& error) const;
    bool MakeFile(const File& file, std::vector<std::uint8_t>& output, std::string& error) const;

    Release m_release;
    std::filesystem::path m_root;
    std::filesystem::path m_cache;
    std::unique_ptr<RangeStore> m_archive;
    std::vector<std::unique_ptr<RangeStore>> m_packs; // by source of the index
    RangeStore* m_gone{};                             // the asset the server does not have
    UpdatePack::Index m_index;
    std::map<std::string, std::filesystem::path> m_held; // hash of an installed file -> where it lies
    std::vector<File> m_files;
    std::vector<std::string> m_directories;
    std::string m_rows; // the manifest's file rows as they are
    std::size_t m_declared{};
    bool m_ranged{}; // the server answers ranged requests
};
