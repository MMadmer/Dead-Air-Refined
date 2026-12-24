// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The files of a module's release, laid down in a folder beside the installed module.
//
// The release's index names every file with its hash and the place of its record in a package
// (docs/dead-air/MOD_UPDATES.md, 2.2). What the installed module holds is linked, under whatever
// path the new version wants it; the rest is fetched and made the cheapest way (UpdateFiles.h), out
// of the packages alone when the release has no update pack.

#include "UpdateFiles.h"

class ModuleUpdate
{
public:
    using Asset = UpdateFiles::Asset;

    struct File
    {
        std::string path; // relative to the module, forward slashes, held to the index's rules
        std::string sha256;
        std::uint64_t size{};
        std::uint32_t package{};
        ByteRange record; // the stored data inside the package
        bool deflated{};
    };

    struct Release
    {
        std::vector<Asset> packages;
        Asset pack; // without a name when the release has none
        UpdateFiles::Elsewhere elsewhere;
        std::vector<File> files;
    };

    // `installed` is empty for a module that is not there yet. `cache` belongs to this release alone
    // and is the caller's to remove.
    ModuleUpdate(Release release, std::filesystem::path installed, std::filesystem::path payload, std::filesystem::path cache);

    // About what an update will download, instead of Prepare. A file of the size the release names
    // under its path is taken for the same; the others are read when the release has an update pack,
    // because a patch starts from what they are. The answer holds as long as the release and the
    // installed module do: it is the caller's to keep. Nothing is estimated when it was cancelled.
    std::uint64_t Estimate(const std::stop_token& cancel);

    // How far it came; `error` says in words why no further.
    enum class Result
    {
        Done,
        Network, // the connection brings nothing
        Server,  // the server answers, and not with the release
        Disk,
        Damaged, // a file is not what the index says, however often it is fetched
        Cancelled
    };

    // Hashes the installed module, links what the release still wants into the payload folder, which
    // is there and empty, and chooses the ways of the rest. `progress` counts the bytes hashed.
    Result Prepare(UpdateFiles::Progress progress, const std::stop_token& cancel, std::string& error);

    std::size_t Reused() const { return m_reused; }
    std::uint64_t DownloadBytes() const { return m_files.DownloadBytes(); }
    // How the differing files are made, for the log.
    std::string Describe() const { return m_files.Describe(); }
    // Room the payload and the bytes fetched for it will take.
    std::uint64_t SpaceNeeded() const { return m_writeBytes + DownloadBytes(); }

    // Fetches and writes the rest of the payload.
    Result Build(UpdateFiles::Progress progress, const std::stop_token& cancel, std::string& error);

private:
    std::filesystem::path Installed(const File& file) const;
    void Want(const File& file);
    bool HashInstalled(UpdateFiles::Progress progress, const std::stop_token& cancel);
    bool Link(const std::filesystem::path& source, const std::string& path);
    Result Write(std::size_t index, std::string& error);

    Release m_release;
    std::filesystem::path m_installed;
    std::filesystem::path m_payload;
    std::vector<std::unique_ptr<RangeStore>> m_packages;
    UpdateFiles m_files;
    std::map<std::string, std::filesystem::path> m_here; // hash -> an installed file
    std::vector<const File*> m_wanted;                   // of m_files, one for one
    std::vector<std::pair<const File*, const File*>> m_repeats; // a file, and the wanted one of the same content
    std::size_t m_reused{};
    std::uint64_t m_writeBytes{};
    bool m_links{true}; // the volume has hard links
};
