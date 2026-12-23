// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "RangeStore.h"

#include <algorithm>
#include <sstream>

namespace
{
// Written down this often: what an interruption costs at most.
constexpr std::uint64_t NoteBytes = 1024 * 1024;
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

RangeStore::RangeStore(std::filesystem::path folder, std::string key, std::wstring url, std::uint64_t size)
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
    std::istringstream lines(text.substr(0, text.rfind('\n') + 1));
    std::uint64_t begin = 0;
    std::uint64_t length = 0;
    std::uint64_t place = 0;
    while (lines >> begin >> length >> place)
    {
        if (!length || begin > m_size || length > m_size - begin || place > held || length > held - place)
            continue;
        Cut({begin, begin + length});
        Add(begin, begin + length, place);
    }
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

bool RangeStore::Append(std::uint64_t begin, const std::uint8_t* data, std::size_t size)
{
    std::lock_guard guard(m_mutex);
    if (!m_data.is_open())
    {
        std::error_code error;
        std::filesystem::create_directories(m_folder, error);
        m_data.open(DataPath(), std::ios::binary | std::ios::app);
        const std::uint64_t held = std::filesystem::file_size(DataPath(), error);
        if (!m_data || error)
            return false;
        m_written = held;
    }
    if (!m_data.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size)))
        return false;
    Add(begin, begin + size, m_written);
    m_unsaid += std::to_string(begin) + ' ' + std::to_string(size) + ' ' + std::to_string(m_written) + '\n';
    m_written += size;
    m_unsaidBytes += size;
    return m_unsaidBytes < NoteBytes || Note();
}

bool RangeStore::Note()
{
    if (m_unsaid.empty())
        return true;
    if (!m_data.flush())
        return false;
    std::ofstream ranges(RangesPath(), std::ios::binary | std::ios::app);
    if (!(ranges << m_unsaid) || !ranges.flush())
        return false;
    m_unsaid.clear();
    m_unsaidBytes = 0;
    return true;
}

HttpClient::Outcome RangeStore::Fetch(HttpClient::Session& session, ByteRange range, std::atomic<std::uint64_t>* progress,
    const std::atomic_bool& cancel, std::string& error)
{
    std::vector<ByteRange> absent;
    {
        std::lock_guard guard(m_mutex);
        absent = Absent(range);
    }
    HttpClient::Asset asset{m_url, m_size, {}};
    HttpClient::Outcome outcome = HttpClient::Outcome::Done;
    const auto fetch = [&](ByteRange part)
    {
        std::uint64_t position = part.begin;
        return HttpClient::FetchRange(session, asset, part.begin, part.end, [&](const std::uint8_t* data, std::size_t size)
        {
            if (!Append(position, data, size))
                return false;
            position += size;
            if (progress)
                progress->fetch_add(size, std::memory_order_relaxed);
            return true;
        }, cancel, error);
    };
    for (const ByteRange& part : absent)
    {
        outcome = fetch(part);
        if (outcome != HttpClient::Outcome::Done)
            break;
    }
    if (outcome == HttpClient::Outcome::NoRanges && !range.begin && range.end == m_size)
    {
        Forget(range);
        outcome = fetch(range);
    }
    std::lock_guard guard(m_mutex);
    if (outcome == HttpClient::Outcome::Rejected || !Note())
    {
        error = "the update cache could not be written";
        return HttpClient::Outcome::Rejected;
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
    m_unsaid.clear();
    m_unsaidBytes = 0;
    if (m_data.is_open())
        m_data.flush();
    std::ofstream ranges(RangesPath(), std::ios::binary | std::ios::trunc);
    for (const auto& [begin, piece] : m_pieces)
        ranges << begin << ' ' << piece.end - begin << ' ' << piece.place << '\n';
}
