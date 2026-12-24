// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What has been fetched of a published asset, kept on the disk.
//
// A download goes on where it stopped, inside a record too, and after a restart of the game as
// well: the bytes lie in <key>.data in the order they arrived and <key>.ranges says which bytes of
// the asset they are, a line per run, written after the bytes. Nothing here vouches for them -
// whoever reads a record checks its hash, and gives back what was wrong with Forget.

#include "xrNet/Client.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

struct ByteRange
{
    std::uint64_t begin{};
    std::uint64_t end{};
};

// Ascending ranges, the ones closer to each other than `gap` made one: a new request costs more
// than the bytes between them.
std::vector<ByteRange> MergeRanges(std::vector<ByteRange> ranges, std::uint64_t gap);

class RangeStore
{
public:
    // `key` names the asset for good: a file of another content has another key. A size of zero is
    // not known: the first answer says it, and it is kept with the bytes.
    RangeStore(std::filesystem::path folder, std::string key, std::string url, std::uint64_t size);

    const std::string& Url() const { return m_url; }
    std::uint64_t Size() const;

    // Bytes of the range that are not here yet.
    std::uint64_t Missing(ByteRange range) const;

    // Fetches what is not here of the range, and no further than the asset goes. `progress` counts
    // the bytes as they arrive.
    Net::Outcome Fetch(Net::Client& client, ByteRange range, std::atomic<std::uint64_t>* progress,
        const std::stop_token& cancel, std::string& error);

    // Hands a range that is here to `sink`, in order.
    bool Read(ByteRange range, const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink) const;
    bool Read(ByteRange range, std::vector<std::uint8_t>& bytes) const;

    void Forget(ByteRange range);
    // Forgets everything and removes the files.
    void Remove();

private:
    struct Piece
    {
        std::uint64_t end{};
        std::uint64_t place{}; // in the data file
    };
    struct Run
    {
        std::uint64_t begin{};
        std::uint64_t size{};
        std::uint64_t place{};
    };

    std::filesystem::path DataPath() const { return m_folder / (m_key + ".data"); }
    std::filesystem::path RangesPath() const { return m_folder / (m_key + ".ranges"); }
    void Learn(const Net::Asset& asset, const std::string& direct);
    bool Open();
    bool Append(std::uint64_t begin, const std::uint8_t* data, std::size_t size);
    bool Note();
    void Abandon();
    void Add(std::uint64_t begin, std::uint64_t end, std::uint64_t place);
    void Cut(ByteRange range);
    std::vector<ByteRange> Absent(ByteRange range) const;

    std::filesystem::path m_folder;
    std::string m_key;
    std::string m_url;

    mutable std::mutex m_mutex;
    std::uint64_t m_size{};
    std::string m_direct; // where the download redirects to: the next request goes there at once
    std::map<std::uint64_t, Piece> m_pieces; // by begin, none over another
    std::ofstream m_data;
    std::uint64_t m_written{};
    std::vector<Run> m_fresh; // not flushed yet, and not in .ranges
    std::uint64_t m_freshBytes{};
    bool m_rewrite{}; // .ranges is torn or lacks something: it is written anew as a whole
};
