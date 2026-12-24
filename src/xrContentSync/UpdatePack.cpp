// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdatePack.h"

#include "ContentManifest.h"
#include "ImagePatch.h"

#include <zstd.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <map>
#include <memory>

namespace
{
using namespace UpdatePack;

std::uint32_t get_u32(const std::uint8_t* data)
{
    return static_cast<std::uint32_t>(data[0]) | static_cast<std::uint32_t>(data[1]) << 8 |
        static_cast<std::uint32_t>(data[2]) << 16 | static_cast<std::uint32_t>(data[3]) << 24;
}

struct FreeContext
{
    void operator()(ZSTD_DCtx* context) const { ZSTD_freeDCtx(context); }
};

ZSTD_DCtx* context()
{
    thread_local const std::unique_ptr<ZSTD_DCtx, FreeContext> own{ZSTD_createDCtx()};
    return own.get();
}

bool unpack(Bytes frame, Bytes dictionary, std::span<std::uint8_t> output)
{
    ZSTD_DCtx* const own = context();
    return own && ZSTD_decompress_usingDict(own, output.data(), output.size(), frame.data(), frame.size(),
        dictionary.data(), dictionary.size()) == output.size();
}

std::vector<std::string_view> words_of(std::string_view line)
{
    std::vector<std::string_view> words;
    while (!line.empty())
    {
        const std::size_t end = line.find(' ');
        words.push_back(line.substr(0, end));
        line = end == std::string_view::npos ? std::string_view{} : line.substr(end + 1);
    }
    return words;
}

bool number(std::string_view text, std::uint64_t& value)
{
    const auto [end, failure] = std::from_chars(text.data(), text.data() + text.size(), value);
    return failure == std::errc{} && end == text.data() + text.size();
}

// Bytes of a pack out of its store, fetched when they are not there.
Net::Outcome read_pack_bytes(RangeStore& pack, Net::Client& client, ByteRange range, std::vector<std::uint8_t>& bytes,
    const std::stop_token& cancel, std::string& error)
{
    const Net::Outcome outcome = pack.Fetch(client, range, nullptr, cancel, error);
    if (outcome != Net::Outcome::Done)
        return outcome;
    range.end = std::min(range.end, pack.Size());
    if (range.begin <= range.end && pack.Read(range, bytes))
        return Net::Outcome::Done;
    error = "the update cache could not be read";
    return Net::Outcome::Rejected;
}

// A tag or an asset name becomes a part of an address.
bool plain_name(std::string_view name)
{
    return !name.empty() && name.size() <= 128 && name.find("..") == std::string_view::npos &&
        std::ranges::all_of(name, [](char c)
        { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'; });
}

bool make_image(Bytes data, Bytes base, std::vector<std::uint8_t>& output, std::string& error)
{
    constexpr std::size_t Head = ImagePatch::StreamCount * 8;
    ImagePatch::Streams streams;
    std::uint64_t at = Head;
    if (data.size() < Head)
        return false;
    for (unsigned index = 0; index != ImagePatch::StreamCount; ++index)
    {
        const std::uint32_t size = get_u32(data.data() + index * 8);
        const std::uint32_t packed = get_u32(data.data() + index * 8 + 4);
        if (size > ImagePatch::MaximumImage || packed > data.size() - at)
            return false;
        streams[index].resize(size);
        if (!Unpack(data.subspan(static_cast<std::size_t>(at), packed), streams[index]))
            return false;
        at += packed;
    }
    return at == data.size() && ImagePatch::Apply(base, streams, output, error);
}
} // namespace

namespace UpdatePack
{
std::string Name(const std::string& asset) { return asset + ".pack"; }

bool Unpack(Bytes frame, std::span<std::uint8_t> output)
{
    if (frame.size() == output.size())
    {
        std::ranges::copy(frame, output.begin());
        return true;
    }
    return unpack(frame, {}, output);
}

bool ParseHead(Bytes head, std::uint32_t& packed, std::uint32_t& unpacked)
{
    if (head.size() < HeadBytes || std::memcmp(head.data(), Magic, 8) != 0)
        return false;
    packed = get_u32(head.data() + 8);
    unpacked = get_u32(head.data() + 12);
    return packed && unpacked && packed <= MaximumIndexBytes && unpacked <= MaximumIndexBytes;
}

bool ParseIndex(Bytes packed, std::uint32_t unpacked, std::uint64_t packSize, Index& index, std::string& error)
{
    index = {};
    index.sources.push_back({{}, {}, packSize});
    std::string text(unpacked, '\0');
    if (!Unpack(packed, {reinterpret_cast<std::uint8_t*>(text.data()), text.size()}))
    {
        error = "the pack's index is damaged";
        return false;
    }

    error = "the pack's index is malformed";
    std::string target;
    std::uint64_t size = 0;
    for (std::string_view rest = text; !rest.empty();)
    {
        const std::size_t end = rest.find('\n');
        const std::vector<std::string_view> words = words_of(rest.substr(0, end));
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        if (words.empty())
            continue;
        const std::string_view word = words[0];
        if (word == "source")
        {
            Source source;
            if (words.size() < 4 || !plain_name(words[1]) || !plain_name(words[2]) || !number(words[3], source.size))
                return false;
            source.tag = words[1];
            source.asset = words[2];
            index.sources.push_back(std::move(source));
            target.clear();
            continue;
        }
        if (word == "file")
        {
            if (words.size() < 3 || !number(words[2], size))
                return false;
            target = words[1];
            if (!ContentManifest::IsSha256Hex(target))
                return false;
            continue;
        }

        Record record;
        const bool patch = word == "image" || word == "bytes";
        if (word == "whole")
            record.way = Way::Whole;
        else if (patch)
            record.way = word == "image" ? Way::Image : Way::Bytes;
        else if (word == "chunks")
            record.way = Way::Chunks;
        else
            continue;
        std::uint64_t count = 0;
        if (words.size() < (word == "whole" ? 3u : 4u) || target.empty() || !number(words[1], record.offset) ||
            !number(words[2], record.packed) || (record.way == Way::Chunks && !number(words[3], count)))
            return false;
        const std::uint64_t whole = index.sources.back().size;
        if (record.offset > whole || record.packed > whole - record.offset || !record.packed || count > UINT32_MAX)
            return false;
        // Too large for what this client makes in memory, so no way for it.
        if (record.way != Way::Chunks && size > MaximumFile)
            continue;
        if (patch)
        {
            record.from = words[3];
            if (!ContentManifest::IsSha256Hex(record.from))
                return false;
        }
        record.count = static_cast<std::uint32_t>(count);
        record.source = static_cast<std::uint32_t>(index.sources.size() - 1);
        record.target = target;
        record.size = size;
        index.records.push_back(std::move(record));
    }
    std::ranges::stable_sort(index.records, {}, &Record::target);
    error.clear();
    return true;
}

Net::Outcome ReadIndex(RangeStore& pack, Net::Client& client, std::uint64_t first, Index& index,
    const std::stop_token& cancel, std::string& error)
{
    using Net::Outcome;
    std::vector<std::uint8_t> bytes;
    if (const Outcome outcome = read_pack_bytes(pack, client, {0, first}, bytes, cancel, error); outcome != Outcome::Done)
        return outcome;
    const std::uint64_t size = pack.Size();
    std::uint32_t packed = 0;
    std::uint32_t unpacked = 0;
    if (ParseHead(bytes, packed, unpacked) && packed <= size - HeadBytes)
    {
        const ByteRange range{HeadBytes, HeadBytes + static_cast<std::uint64_t>(packed)};
        if (const Outcome outcome = read_pack_bytes(pack, client, range, bytes, cancel, error); outcome != Outcome::Done)
            return outcome;
        if (ParseIndex(bytes, unpacked, size, index, error))
            return Outcome::Done;
    }
    else
        error = "the pack is damaged";
    pack.Remove();
    return Outcome::Rejected;
}

std::span<const Record> RecordsOf(const Index& index, const std::string& target)
{
    return std::ranges::equal_range(index.records, target, {}, &Record::target);
}

Route Cheapest(const Index& index, const std::string& target, const std::function<bool(const std::string&)>& held,
    const std::function<std::uint64_t(const Record&)>& cost)
{
    // From the target towards what is held: the record that leads on from each file reached.
    struct Reached
    {
        std::uint64_t cost{};
        const Record* record{};
        std::string next;
        bool done{};
    };
    std::map<std::string, Reached> files;
    files[target];
    const std::string nothing; // what a whole record is made of
    while (true)
    {
        auto nearest = files.end();
        for (auto file = files.begin(); file != files.end(); ++file)
            if (!file->second.done && (nearest == files.end() || file->second.cost < nearest->second.cost))
                nearest = file;
        if (nearest == files.end())
            return {};
        nearest->second.done = true;
        const std::string name = nearest->first;
        const std::uint64_t spent = nearest->second.cost;
        if (name == nothing || held(name))
        {
            Route route{{}, spent};
            for (std::string at = name; at != target; at = files[at].next)
                route.records.push_back(files[at].record);
            return route;
        }
        for (const Record& record : RecordsOf(index, name))
        {
            if (record.way == Way::Chunks)
                continue;
            const std::uint64_t total = spent + cost(record);
            const auto [file, fresh] = files.try_emplace(record.from);
            if (fresh || (!file->second.done && total < file->second.cost))
                file->second = {total, &record, name, false};
        }
    }
}

bool Make(const Record& record, Bytes data, Bytes base, std::vector<std::uint8_t>& output, std::string& error)
{
    bool ok = false;
    if (record.way == Way::Image)
        ok = make_image(data, base, output, error) && output.size() == record.size;
    else if (record.way != Way::Chunks)
    {
        output.resize(static_cast<std::size_t>(record.size));
        ok = record.way == Way::Whole ? Unpack(data, output) : unpack(data, base, output);
    }
    if (!ok && error.empty())
        error = "a record of the update pack is damaged";
    return ok;
}

bool UnpackWhole(const Record& record, const std::function<bool(const Sink& feed)>& read, const Sink& sink)
{
    if (record.packed == record.size)
        return read(sink);

    // Of its own, because it holds the window, which is as large as the file up to the decoder's limit.
    const std::unique_ptr<ZSTD_DCtx, FreeContext> own{ZSTD_createDCtx()};
    std::vector<std::uint8_t> output(ZSTD_DStreamOutSize());
    std::uint64_t made = 0;
    std::size_t rest = 1; // nothing when the frame has ended
    const bool fed = own && read([&](const std::uint8_t* data, std::size_t size)
    {
        ZSTD_inBuffer in{data, size, 0};
        for (bool more = rest != 0; more;)
        {
            ZSTD_outBuffer out{output.data(), output.size(), 0};
            rest = ZSTD_decompressStream(own.get(), &out, &in);
            made += out.pos;
            if (ZSTD_isError(rest) || made > record.size || (out.pos && !sink(output.data(), out.pos)))
                return false;
            // A buffer filled to its end may leave something behind in the decoder.
            more = rest && (in.pos != in.size || out.pos == out.size);
        }
        return in.pos == in.size;
    });
    return fed && !rest && made == record.size;
}

bool ParseChunks(const Record& record, Bytes table, std::uint64_t packSize, Chunks& chunks, std::string& error)
{
    chunks = {};
    error = "the pack's chunk table is damaged";
    const std::uint64_t bytes = static_cast<std::uint64_t>(record.count) * ChunkRecordBytes;
    if (record.way != Way::Chunks || !bytes || bytes > ContentChunks::MaximumMapBytes)
        return false;
    std::vector<std::uint8_t> rows(static_cast<std::size_t>(bytes));
    if (!Unpack(table, rows))
        return false;

    chunks.map.targetHash = record.target;
    chunks.map.targetSize = record.size;
    chunks.map.chunks.reserve(record.count);
    chunks.places.reserve(record.count + 1ull);
    std::uint64_t offset = 0;
    std::uint64_t place = record.offset + record.packed;
    for (std::uint32_t index = 0; index != record.count; ++index)
    {
        const std::uint8_t* row = rows.data() + static_cast<std::size_t>(index) * ChunkRecordBytes;
        ContentChunks::Chunk chunk{offset, get_u32(row), {}};
        const std::uint32_t packed = get_u32(row + 4);
        std::memcpy(chunk.key.data(), row + 8, chunk.key.size());
        if (!chunk.length || chunk.length > ContentChunks::MaximumChunk || chunk.length > record.size - offset || !packed ||
            packed > chunk.length || packed > packSize - place)
            return false;
        chunks.map.chunks.push_back(chunk);
        chunks.places.push_back(place);
        offset += chunk.length;
        place += packed;
    }
    if (offset != record.size)
        return false;
    chunks.places.push_back(place);
    error.clear();
    return true;
}

Net::Outcome ReadChunks(RangeStore& pack, Net::Client& client, const Record& record, Chunks& chunks,
    const std::stop_token& cancel, std::string& error)
{
    const ByteRange range{record.offset, record.offset + record.packed};
    std::vector<std::uint8_t> table;
    if (const Net::Outcome outcome = read_pack_bytes(pack, client, range, table, cancel, error); outcome != Net::Outcome::Done)
        return outcome;
    if (ParseChunks(record, table, pack.Size(), chunks, error))
        return Net::Outcome::Done;
    pack.Forget(range);
    return Net::Outcome::Rejected;
}

Frames::Frames(const Chunks& chunks, ByteRange frames)
    : m_chunks(chunks), m_next(static_cast<std::size_t>(std::ranges::lower_bound(chunks.places, frames.begin) - chunks.places.begin())),
      m_output(ContentChunks::MaximumChunk)
{
}

bool Frames::Feed(Bytes data, const Take& take)
{
    while (!data.empty())
    {
        if (m_next >= m_chunks.map.chunks.size())
        {
            m_damaged = true;
            return false;
        }
        const auto length = static_cast<std::size_t>(m_chunks.places[m_next + 1] - m_chunks.places[m_next]);
        Bytes frame = data.first(std::min(data.size(), length - m_frame.size()));
        data = data.subspan(frame.size());
        if (frame.size() != length)
        {
            m_frame.insert(m_frame.end(), frame.begin(), frame.end());
            if (m_frame.size() != length)
                return true;
            frame = m_frame;
        }
        const ContentChunks::Chunk& chunk = m_chunks.map.chunks[m_next++];
        const std::span<std::uint8_t> output = std::span(m_output).first(chunk.length);
        if (!Unpack(frame, output))
        {
            m_damaged = true;
            return false;
        }
        m_frame.clear();
        if (!take(chunk, output))
            return false;
    }
    return true;
}

ByteRange FramesOf(const Chunks& chunks, const ContentChunks::Segment& segment)
{
    const auto index_of = [&](std::uint64_t offset)
    {
        const auto next = std::ranges::upper_bound(chunks.map.chunks, offset, {}, &ContentChunks::Chunk::offset);
        return static_cast<std::size_t>(next - chunks.map.chunks.begin()) - 1;
    };
    return {chunks.places[index_of(segment.targetOffset)],
        chunks.places[index_of(segment.targetOffset + segment.length - 1) + 1]};
}
} // namespace UpdatePack
