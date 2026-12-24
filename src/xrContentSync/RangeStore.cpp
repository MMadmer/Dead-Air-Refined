// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "RangeStore.h"

#include <algorithm>
#include <sstream>

namespace
{
// Written down this often: what an interruption costs at most.
constexpr std::uint64_t NoteBytes = 1024 * 1024;
// The line of .ranges that says how long the asset is.
constexpr std::string_view SizeWord = "size ";
}

std::vector<ByteRange> MergeRanges(std::vector<ByteRange> ranges, std::uint64_t gap)
{
    std::ranges::sort(ranges, {}, &ByteRange::begin);
    std::vector<ByteRange> merged;
    for (const ByteRange& range : ranges)
    {
        if (range.begin >= range.end)
            continue;
        if (!merged.empty() && range.begin <= merged.back().end + gap)
            merged.back().end = std::max(merged.back().end, range.end);
        else
            merged.push_back(range);
    }
    return merged;
}

RangeStore::RangeStore(std::filesystem::path folder, std::string key, std::string url, std::uint64_t size)
    : m_folder(std::move(folder)), m_key(std::move(key)), m_url(std::move(url)), m_size(size)
{
    std::error_code error;
    const std::uint64_t held = std::filesystem::file_size(DataPath(), error);
    if (error)
        return;
    m_written = held;

    std::ifstream file(RangesPath(), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    // A line cut by a crash has no end and says nothing.
    const std::size_t whole = text.rfind('\n') + 1;
    std::istringstream lines(text.substr(0, whole));
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream words(line);
        if (line.starts_with(SizeWord))
        {
            if (std::uint64_t said = 0; !m_size && words.ignore(SizeWord.size()) >> said)
                m_size = said;
            continue;
        }
        Run run;
        if (!(words >> run.begin >> run.size >> run.place) || !run.size || run.begin > m_size || run.size > m_size - run.begin ||
            run.place > held || run.size > held - run.place)
            continue;
        Cut({run.begin, run.begin + run.size});
        Add(run.begin, run.begin + run.size, run.place);
    }
    // What would be added behind a cut line would be lost with it.
    m_rewrite = whole != text.size() || !m_size;
}

std::uint64_t RangeStore::Size() const
{
    std::lock_guard guard(m_mutex);
    return m_size;
}

void RangeStore::Add(std::uint64_t begin, std::uint64_t end, std::uint64_t place)
{
    const auto next = m_pieces.upper_bound(begin);
    if (next != m_pieces.begin())
    {
        const auto last = std::prev(next);
        if (last->second.end == begin && last->second.place + (begin - last->first) == place)
        {
            last->second.end = end;
            return;
        }
    }
    m_pieces[begin] = {end, place};
}

void RangeStore::Cut(ByteRange range)
{
    auto piece = m_pieces.upper_bound(range.begin);
    if (piece != m_pieces.begin())
        --piece;
    while (piece != m_pieces.end() && piece->first < range.end)
    {
        const std::uint64_t begin = piece->first;
        const Piece held = piece->second;
        if (held.end <= range.begin)
        {
            ++piece;
            continue;
        }
        piece = m_pieces.erase(piece);
        if (begin < range.begin)
            m_pieces[begin] = {range.begin, held.place};
        if (held.end > range.end)
            piece = m_pieces.emplace(range.end, Piece{held.end, held.place + (range.end - begin)}).first;
    }
}

std::vector<ByteRange> RangeStore::Absent(ByteRange range) const
{
    std::vector<ByteRange> absent;
    auto piece = m_pieces.upper_bound(range.begin);
    if (piece != m_pieces.begin() && std::prev(piece)->second.end > range.begin)
        --piece;
    for (; piece != m_pieces.end() && piece->first < range.end; ++piece)
    {
        if (piece->first > range.begin)
            absent.push_back({range.begin, piece->first});
        range.begin = std::max(range.begin, piece->second.end);
    }
    if (range.begin < range.end)
        absent.push_back(range);
    return absent;
}

std::uint64_t RangeStore::Missing(ByteRange range) const
{
    std::lock_guard guard(m_mutex);
    std::uint64_t bytes = 0;
    for (const ByteRange& absent : Absent(range))
        bytes += absent.end - absent.begin;
    return bytes;
}

bool RangeStore::Open()
{
    std::error_code error;
    std::filesystem::create_directories(m_folder, error);
    m_data.open(DataPath(), std::ios::binary | std::ios::app);
    const std::uint64_t held = std::filesystem::file_size(DataPath(), error);
    if (!m_data || error)
    {
        m_data.close();
        return false;
    }
    m_written = held;
    // The lines of a file that is gone say nothing of this one.
    m_rewrite = m_rewrite || !held;
    return true;
}

bool RangeStore::Append(std::uint64_t begin, const std::uint8_t* data, std::size_t size)
{
    std::lock_guard guard(m_mutex);
    if (!m_data.is_open() && !Open())
        return false;
    if (!m_data.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size)))
    {
        Abandon();
        return false;
    }
    Add(begin, begin + size, m_written);
    m_fresh.push_back({begin, size, m_written});
    m_written += size;
    m_freshBytes += size;
    return m_freshBytes < NoteBytes || Note();
}

// Of what was written since the last flush nobody can tell what lies in the file: it is not here.
void RangeStore::Abandon()
{
    m_data.close();
    for (const Run& run : m_fresh)
        Cut({run.begin, run.begin + run.size});
    m_fresh.clear();
    m_freshBytes = 0;
}

bool RangeStore::Note()
{
    if (m_fresh.empty() && !m_rewrite)
        return true;
    if (m_data.is_open() && !m_data.flush())
    {
        Abandon();
        return false;
    }
    if (m_pieces.empty())
    {
        // Nothing is here, and there is no list of nothing.
        m_fresh.clear();
        m_freshBytes = 0;
        m_rewrite = true;
        std::error_code error;
        std::filesystem::remove(RangesPath(), error);
        return !error;
    }
    std::ofstream ranges(RangesPath(), std::ios::binary | (m_rewrite ? std::ios::trunc : std::ios::app));
    if (m_rewrite)
    {
        ranges << SizeWord << m_size << '\n';
        for (const auto& [begin, piece] : m_pieces)
            ranges << begin << ' ' << piece.end - begin << ' ' << piece.place << '\n';
    }
    else
        for (const Run& run : m_fresh)
            ranges << run.begin << ' ' << run.size << ' ' << run.place << '\n';
    m_rewrite = !ranges.flush();
    m_fresh.clear();
    m_freshBytes = 0;
    return !m_rewrite;
}

// What a request found out about the asset. `direct` is the address it was made with: when that did not change, the one
// another thread has been given meanwhile stays.
void RangeStore::Learn(const Net::Asset& asset, const std::string& direct)
{
    std::lock_guard guard(m_mutex);
    if (asset.direct != direct)
        m_direct = asset.direct;
    if (!m_size)
        m_size = asset.size;
}

Net::Outcome RangeStore::Fetch(Net::Client& client, ByteRange range, std::atomic<std::uint64_t>* progress,
    const std::stop_token& cancel, std::string& error)
{
    std::vector<ByteRange> absent;
    Net::Asset asset{m_url};
    {
        std::lock_guard guard(m_mutex);
        if (m_size)
            range.end = std::min(range.end, m_size);
        absent = Absent(range);
        asset.size = m_size;
        asset.direct = m_direct;
    }
    Net::Outcome outcome = Net::Outcome::Done;
    const auto fetch = [&](ByteRange part)
    {
        std::uint64_t position = part.begin;
        const bool known = asset.size != 0;
        const std::string direct = asset.direct;
        const Net::Outcome fetched = Net::FetchRange(client, asset, part.begin, part.end, [&](const std::uint8_t* data, std::size_t size)
        {
            // The list of the runs says the size first.
            if (!known && position == part.begin)
                Learn(asset, direct);
            if (!Append(position, data, size))
                return false;
            position += size;
            if (progress)
                progress->fetch_add(size, std::memory_order_relaxed);
            return true;
        }, cancel, error);
        Learn(asset, direct);
        return fetched;
    };
    for (const ByteRange& part : absent)
    {
        outcome = fetch(part);
        if (outcome != Net::Outcome::Done)
            break;
    }
    if (outcome == Net::Outcome::NoRanges && !range.begin && range.end == asset.size)
    {
        Forget(range);
        outcome = fetch(range);
    }
    std::lock_guard guard(m_mutex);
    if (outcome == Net::Outcome::Rejected || !Note())
    {
        error = "the update cache could not be written";
        return Net::Outcome::Rejected;
    }
    return outcome;
}

bool RangeStore::Read(ByteRange range, const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink) const
{
    std::vector<std::pair<std::uint64_t, std::uint64_t>> places; // where, how much
    {
        std::lock_guard guard(m_mutex);
        if (!Absent(range).empty())
            return false;
        for (std::uint64_t at = range.begin; at < range.end;)
        {
            const auto piece = std::prev(m_pieces.upper_bound(at));
            const std::uint64_t end = std::min(piece->second.end, range.end);
            places.emplace_back(piece->second.place + (at - piece->first), end - at);
            at = end;
        }
    }
    std::ifstream file(DataPath(), std::ios::binary);
    std::vector<std::uint8_t> buffer;
    for (auto [place, length] : places)
    {
        file.seekg(static_cast<std::streamoff>(place));
        while (length)
        {
            buffer.resize(static_cast<std::size_t>(std::min<std::uint64_t>(length, 1024 * 1024)));
            if (!file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size())) ||
                !sink(buffer.data(), buffer.size()))
                return false;
            length -= buffer.size();
        }
    }
    return true;
}

bool RangeStore::Read(ByteRange range, std::vector<std::uint8_t>& bytes) const
{
    bytes.clear();
    bytes.reserve(static_cast<std::size_t>(range.end - range.begin));
    return Read(range, [&](const std::uint8_t* data, std::size_t size)
    {
        bytes.insert(bytes.end(), data, data + size);
        return true;
    });
}

void RangeStore::Forget(ByteRange range)
{
    std::lock_guard guard(m_mutex);
    Cut(range);
    // The lines of what is left replace the lines of before: a line can only add.
    m_rewrite = true;
    Note();
}

void RangeStore::Remove()
{
    std::lock_guard guard(m_mutex);
    m_data.close();
    m_data.clear();
    m_pieces.clear();
    m_fresh.clear();
    m_freshBytes = 0;
    m_written = 0;
    m_rewrite = false;
    std::error_code error;
    std::filesystem::remove(DataPath(), error);
    std::filesystem::remove(RangesPath(), error);
}
