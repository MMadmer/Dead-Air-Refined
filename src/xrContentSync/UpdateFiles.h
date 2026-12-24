// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The files of a release that an installation lacks, each made the way that fetches the least.
//
// A release publishes archives that hold every file whole and may publish an update pack beside
// them (UpdatePack.h). For each file the cheapest way is taken: patches from what is installed, one
// or a chain of them, the chunks the installation lacks, the file packed whole, or its record in the
// archive. What is made is checked against the hash the release names.
//
// Every byte fetched is kept (RangeStore.h), so a download goes on where it stopped, after a restart
// of the game as well. The update of the game (EngineUpdate.h) and of a module (ModuleUpdate.h) are
// made of this.

#include "RangeStore.h"
#include "UpdatePack.h"

#include <map>
#include <memory>
#include <set>
#include <span>

class UpdateFiles
{
public:
    struct Asset
    {
        std::string name;
        std::wstring url;
        std::uint64_t size{};
        std::string sha256; // lowercase hex
    };
    // Where an asset of another release lies; empty when there is no telling.
    using Elsewhere = std::function<std::wstring(const std::string& tag, const std::string& asset)>;
    using Sink = std::function<bool(const std::uint8_t* data, std::size_t size)>;

    struct File
    {
        std::string name; // for the log
        std::string sha256;
        std::uint64_t size{};
        std::filesystem::path local; // what the installation has in its place, when it has something
        RangeStore* archive{};       // the archive of the release that holds the file whole
        ByteRange record;            // and the bytes of it that are fetched for it

        // The way chosen.
        enum class How
        {
            Record, // out of the archive
            Route,  // records of the packs, one after another
            Chunks  // out of the installed file, the rest out of a pack
        } how{};
        UpdatePack::Route route;
        const UpdatePack::Record* table{}; // the chunk table's
        std::shared_ptr<const UpdatePack::Chunks> chunks;
        ContentChunks::Plan plan;
    };

    // What is counted while bytes arrive. The total changes when another way has to be taken.
    struct Progress
    {
        std::atomic<std::uint64_t>& done;
        std::atomic<std::uint64_t>& total;
    };

    // `cache` keeps what is fetched; it belongs to one release.
    explicit UpdateFiles(std::filesystem::path cache) : m_cache(std::move(cache)) {}

    // A file of the installation whose content is known: what a patch may start from.
    void Hold(const std::string& sha256, const std::filesystem::path& path) { m_held.emplace(sha256, path); }
    void Add(File file) { m_files.push_back(std::move(file)); }

    // Reads the pack's index. Without a pack every file comes out of its archive.
    bool ReadPack(const Asset& pack, const Elsewhere& elsewhere, const std::atomic_bool& cancel);
    // Chooses the way of every file.
    void Choose(const std::atomic_bool& cancel);

    std::vector<File>& Files() { return m_files; }
    const std::vector<File>& Files() const { return m_files; }
    // What is still to be fetched.
    std::uint64_t DownloadBytes() const;
    // How the files are made, for the log.
    std::string Describe() const;

    // Fetches what the files need. A way whose pack is no longer published is chosen anew, and of a
    // server that answers no ranges the archives are asked for whole.
    bool Fetch(std::span<File> files, Progress progress, const std::atomic_bool& cancel, std::string& error);
    // What came out wrong is fetched once more, and after that the file comes out of its archive,
    // which is the release itself.
    bool FetchAgain(File& file, bool archive, Progress progress, const std::atomic_bool& cancel, std::string& error);
    // An archive of the release as it is, going on from whatever of it is here.
    bool FetchWhole(RangeStore& archive, std::atomic<std::uint64_t>& done, const std::atomic_bool& cancel, std::string& error);

    // Makes a file whose way leads through a pack. What the sink got counts only when this is true:
    // then it was the content the release names.
    bool Make(const File& file, const Sink& sink, std::string& error) const;

    // Reads a stored or deflated record: `raw` gets the bytes as they lie, `plain` the content;
    // either may be empty. True when the content is of this size and hash.
    static bool ReadRecord(const RangeStore& archive, ByteRange data, bool deflated, std::uint64_t size,
        const std::string& sha256, const Sink& raw, const Sink& plain);

private:
    struct Need
    {
        RangeStore* store{};
        ByteRange range;
    };
    std::vector<Need> Needs(const File& file) const;
    std::vector<Need> Needs(std::span<const File> files) const;
    std::uint64_t Missing(std::span<const File> files) const;

    void Choose(File& file, const std::atomic_bool& cancel);
    RangeStore* Store(std::uint32_t source) const;
    std::uint64_t Cost(const RangeStore* store, ByteRange range) const;
    std::uint64_t Cost(const UpdatePack::Record& record) const;
    HttpClient::Outcome Load(const std::vector<Need>& needs, std::atomic<std::uint64_t>& done, const std::atomic_bool& cancel,
        RangeStore*& failed, std::string& error) const;

    bool MakeRoute(const File& file, const Sink& sink, std::string& error) const;
    bool MakeChunks(const File& file, const Sink& sink, std::string& error) const;

    std::filesystem::path m_cache;
    std::vector<std::unique_ptr<RangeStore>> m_packs; // by source of the index
    std::set<const RangeStore*> m_gone; // no longer published: good for what was fetched before
    UpdatePack::Index m_index;
    std::map<std::string, std::filesystem::path> m_held; // hash of an installed file -> where it lies
    std::vector<File> m_files;
    bool m_ranged{true}; // the server answers ranged requests
};
