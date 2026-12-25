// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// An update of the game as what really differs, whatever version is installed.
//
// A release publishes one complete archive. Its directory and its manifest, a few kilobytes at its
// end, say what every file must hash to; comparing them with the installation leaves the files that
// differ. They are fetched and made the cheapest way (UpdateFiles.h) and written into a patch archive
// (schema /2, docs/dead-air/AUTO_UPDATE.md) that the installed updater applies like any other.

#include "UpdateArchive.h"
#include "UpdateFiles.h"

class EngineUpdate
{
public:
    using Asset = UpdateFiles::Asset;

    struct Release
    {
        std::string version;
        Asset archive;
        Asset pack; // without a name when the release has none
        UpdateFiles::Elsewhere elsewhere;
    };

    // `cache` belongs to this release alone and is the caller's to remove.
    EngineUpdate(Release release, std::filesystem::path root, std::filesystem::path cache);
    ~EngineUpdate();

    // Compares the release with the installation and chooses the ways. False with a reason when the
    // archive cannot be read by range.
    bool Prepare(const std::stop_token& cancel, std::string& error);

    // What is still to be fetched, valid after Prepare.
    std::uint64_t DownloadBytes() const { return m_files.DownloadBytes(); }
    std::size_t Differing() const { return m_files.Files().size(); }
    std::size_t Declared() const { return m_declared; }
    // How the differing files are made, for the log.
    std::string Describe() const { return m_files.Describe(); }
    // Room the bytes still to be fetched and the patch archive will take.
    std::uint64_t SpaceNeeded() const;

    enum class Result
    {
        Done,
        Interrupted, // the network or the caller: a new call goes on from here
        Failed       // the files do not come out this way
    };

    // Fetches and writes the patch archive against the installed version. `digest` receives the
    // SHA-256 of the archive.
    Result Build(const std::string& installed, const std::filesystem::path& archive, std::string& digest,
        UpdateFiles::Progress progress, const std::stop_token& cancel, std::string& error);

    // The other way: the release's archive as it is, going on from whatever of it is here. What was
    // fetched is removed once the archive is written and checked, so both take room for a moment.
    std::uint64_t WholeBytes() const;
    std::uint64_t WholeSpaceNeeded() const { return WholeBytes() + m_release.archive.size; }
    bool FetchWhole(const std::filesystem::path& archive, std::atomic<std::uint64_t>& progress,
        const std::stop_token& cancel, std::string& error);

private:
    using Entry = UpdateArchive::Entry;
    class Archive;

    bool ReadArchive(const std::stop_token& cancel, std::string& error);
    bool Take(ByteRange range, std::vector<std::uint8_t>& bytes, const std::stop_token& cancel, std::string& error);
    bool Write(std::size_t index, Archive& archive, std::string& error) const;
    bool WriteRecord(const Entry& entry, const std::string& sha256, Archive& archive, std::string& error) const;

    Release m_release;
    std::filesystem::path m_root;
    std::unique_ptr<RangeStore> m_archive;
    UpdateFiles m_files;
    std::vector<Entry> m_entries; // the archive's records of m_files, one for one
    std::vector<std::string> m_directories;
    std::string m_rows; // the manifest's file rows as they are
    std::size_t m_declared{};
};
