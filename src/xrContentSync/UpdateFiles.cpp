// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdateFiles.h"

#include "Inflater.h"
#include "Workers.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <mutex>
#include <utility>

namespace
{
using Net::Outcome;

// What a request of its own is worth in bytes: a way that saves less is not taken for it, and ranges
// closer together than this are fetched in one.
constexpr std::uint64_t RequestCost = 16 * 1024;
// Of bytes that are nowhere to be had: more than any file, and still to be summed up.
constexpr std::uint64_t Unreachable = 1ull << 40;
// One request of a connection; several are open at a time.
constexpr std::uint64_t PieceBytes = 8 * 1024 * 1024;
constexpr unsigned Connections = 3;
// A file whose best other way costs less is not looked at chunk by chunk.
constexpr std::uint64_t ChunksWorth = 256 * 1024;
// What is read of a pack first: all of its index, as a rule.
constexpr std::uint64_t FirstPackBytes = 16 * 1024;
// An installed file is copied in parts of this size.
constexpr std::uint64_t CopyBytes = 1024 * 1024;

bool read_part(std::ifstream& input, std::uint64_t offset, std::span<std::uint8_t> bytes)
{
    input.seekg(static_cast<std::streamoff>(offset));
    return static_cast<bool>(input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())));
}

bool read_whole(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes)
{
    std::error_code failure;
    const std::uint64_t size = std::filesystem::file_size(path, failure);
    if (failure || size > UpdatePack::MaximumFile)
        return false;
    bytes.resize(static_cast<std::size_t>(size));
    std::ifstream input(path, std::ios::binary);
    return read_part(input, 0, bytes);
}

// A run of an installed file.
bool copy_part(std::ifstream& input, std::uint64_t offset, std::uint64_t size, const UpdateFiles::Sink& sink, std::string& error)
{
    std::vector<std::uint8_t> bytes;
    for (const std::uint64_t end = offset + size; offset != end; offset += bytes.size())
    {
        bytes.resize(static_cast<std::size_t>(std::min(end - offset, CopyBytes)));
        if (!read_part(input, offset, bytes))
        {
            error = "an installed file could not be read";
            return false;
        }
        if (!sink(bytes.data(), bytes.size()))
            return false;
    }
    return true;
}
} // namespace

bool UpdateFiles::ReadPack(const Asset& pack, const Elsewhere& elsewhere, const std::stop_token& cancel)
{
    if (pack.name.empty() || pack.size <= UpdatePack::HeadBytes)
        return false;
    auto store = std::make_unique<RangeStore>(m_cache, "pack-" + pack.sha256.substr(0, 16), pack.url, pack.size);
    std::string ignored;
    if (UpdatePack::ReadIndex(*store, m_client, FirstPackBytes, m_index, cancel, ignored) != Outcome::Done)
    {
        m_index = {};
        return false;
    }

    m_packs.push_back(std::move(store));
    for (std::size_t source = 1; source != m_index.sources.size(); ++source)
    {
        const UpdatePack::Source& other = m_index.sources[source];
        const std::string url = elsewhere ? elsewhere(other.tag, other.asset) : std::string{};
        m_packs.push_back(url.empty() ? nullptr :
                                        std::make_unique<RangeStore>(m_cache, "pack-" + other.tag + "-" + std::to_string(other.size), url, other.size));
    }
    return true;
}

RangeStore* UpdateFiles::Store(std::uint32_t source) const { return source < m_packs.size() ? m_packs[source].get() : nullptr; }

std::uint64_t UpdateFiles::Cost(const RangeStore* store, ByteRange range) const
{
    const std::uint64_t missing = store ? store->Missing(range) : Unreachable;
    return !missing ? 0 : !store || m_gone.contains(store) ? Unreachable : missing + RequestCost;
}

std::uint64_t UpdateFiles::Cost(const UpdatePack::Record& record) const
{
    return Cost(Store(record.source), {record.offset, record.offset + record.packed});
}

std::uint64_t UpdateFiles::Cost(const File& file) const
{
    std::uint64_t cost = 0;
    for (const Need& need : Needs(file))
        cost += Cost(need.store, need.range);
    return cost;
}

void UpdateFiles::ChooseRoute(File& file) const
{
    file.how = File::How::Record;
    if (m_held.contains(file.sha256))
    {
        file.how = File::How::Copy;
        return;
    }
    if (!m_ranged)
        return;
    UpdatePack::Route route = UpdatePack::Cheapest(m_index, file.sha256,
        [this](const std::string& hash) { return m_held.contains(hash); },
        [this](const UpdatePack::Record& record) { return Cost(record); });
    if (!route.records.empty() && route.cost < Cost(file))
    {
        file.how = File::How::Route;
        file.route = std::move(route);
    }
}

std::vector<UpdateFiles::Table> UpdateFiles::Tables(std::span<File> files) const
{
    std::vector<Table> tables;
    if (!m_ranged)
        return tables;
    for (File& file : files)
    {
        // A file nothing is known of has its packed copy; only one too large for that comes in chunks
        // from nothing.
        const std::uint64_t best = Cost(file);
        std::error_code absent;
        const bool local = !file.local.empty() && std::filesystem::is_regular_file(file.local, absent);
        if (best < ChunksWorth || (!local && file.size <= UpdatePack::MaximumFile))
            continue;
        for (const UpdatePack::Record& record : UpdatePack::RecordsOf(m_index, file.sha256))
            if (record.way == UpdatePack::Way::Chunks && Store(record.source) && Cost(record) < best)
                tables.push_back({&file, &record});
    }
    return tables;
}

void UpdateFiles::ChooseChunks(const Table& table, const std::stop_token& cancel)
{
    File& file = *table.file;
    RangeStore& store = *Store(table.record->source);
    std::string ignored;
    std::error_code absent;
    ContentChunks::Plan plan;
    std::vector<std::filesystem::path> bases;
    if (!file.local.empty() && std::filesystem::is_regular_file(file.local, absent))
        bases.push_back(file.local);
    auto chunks = std::make_shared<UpdatePack::Chunks>();
    if (UpdatePack::ReadChunks(store, m_client, *table.record, *chunks, cancel, ignored) != Outcome::Done ||
        !ContentChunks::PlanTarget(chunks->map, bases, 0, plan, cancel, ignored))
        return;
    std::uint64_t cost = 0;
    for (const ContentChunks::Segment& segment : plan.segments)
        if (segment.Remote())
            cost += Cost(&store, UpdatePack::FramesOf(*chunks, segment));
    if (cost >= Cost(file))
        return;
    file.how = File::How::Chunks;
    file.table = table.record;
    file.chunks = std::move(chunks);
    file.plan = std::move(plan);
}

void UpdateFiles::Choose(std::span<File> files, const std::stop_token& cancel)
{
    while (true)
    {
        for (File& file : files)
            ChooseRoute(file);
        const std::vector<Table> tables = Tables(files);
        std::vector<Need> needs;
        for (const Table& table : tables)
            needs.push_back({Store(table.record->source), {table.record->offset, table.record->offset + table.record->packed}});
        std::atomic<std::uint64_t> uncounted{};
        std::string ignored;
        RangeStore* failed = nullptr;
        const Outcome outcome = Load(Merged(needs), uncounted, cancel, failed, ignored);
        if (outcome == Outcome::Done)
        {
            for (const Table& table : tables)
                ChooseChunks(table, cancel);
            return;
        }
        if (!Avoid(outcome, failed))
            return;
    }
}

std::vector<UpdateFiles::Need> UpdateFiles::Needs(const File& file) const
{
    std::vector<Need> needs;
    switch (file.how)
    {
    case File::How::Record:
        needs.push_back({file.archive, m_ranged ? file.record : ByteRange{0, file.archive->Size()}});
        break;
    case File::How::Copy: break;
    case File::How::Route:
        for (const UpdatePack::Record* const record : file.route.records)
            needs.push_back({Store(record->source), {record->offset, record->offset + record->packed}});
        break;
    case File::How::Chunks:
        for (const ContentChunks::Segment& segment : file.plan.segments)
            if (segment.Remote())
                needs.push_back({Store(file.table->source), UpdatePack::FramesOf(*file.chunks, segment)});
        break;
    }
    return needs;
}

std::vector<UpdateFiles::Need> UpdateFiles::Merged(const std::vector<Need>& needs)
{
    std::map<RangeStore*, std::vector<ByteRange>> ranges;
    for (const Need& need : needs)
        ranges[need.store].push_back(need.range);
    std::vector<Need> merged;
    for (auto& [store, list] : ranges)
        for (const ByteRange& range : MergeRanges(std::move(list), RequestCost))
            merged.push_back({store, range});
    return merged;
}

std::vector<UpdateFiles::Need> UpdateFiles::Needs(std::span<const File> files) const
{
    std::vector<Need> needs;
    for (const File& file : files)
        std::ranges::copy(Needs(file), std::back_inserter(needs));
    return Merged(needs);
}

std::uint64_t UpdateFiles::Missing(std::span<const File> files) const
{
    std::uint64_t bytes = 0;
    for (const Need& need : Needs(files))
        bytes += need.store->Missing(need.range);
    return bytes;
}

std::uint64_t UpdateFiles::DownloadBytes() const { return Missing(m_files); }

std::string UpdateFiles::Describe() const
{
    std::string text;
    for (const File& file : m_files)
    {
        std::uint64_t bytes = 0;
        for (const Need& need : Needs(file))
            bytes += need.range.end - need.range.begin;
        const std::string how = file.how == File::How::Record ? "whole" :
            file.how == File::How::Copy                        ? "copy" :
            file.how == File::How::Chunks                      ? "chunks" :
            file.route.records.size() == 1 ? (file.route.records[0]->way == UpdatePack::Way::Whole ? "whole" : "patch") :
                                             std::to_string(file.route.records.size()) + " patches";
        text += (text.empty() ? "" : ", ") + file.name + " (" + how + ", " + std::to_string(bytes) + ")";
    }
    return text;
}

Outcome UpdateFiles::Load(const std::vector<Need>& needs, std::atomic<std::uint64_t>& done, const std::stop_token& cancel,
    RangeStore*& failed, std::string& error)
{
    std::vector<Need> pieces;
    for (const Need& need : needs)
    {
        // Of a server without ranges an asset is asked for whole.
        const std::uint64_t length = m_ranged ? PieceBytes : need.range.end - need.range.begin;
        for (std::uint64_t at = need.range.begin; at < need.range.end; at += length)
            pieces.push_back({need.store, {at, std::min(at + length, need.range.end)}});
    }

    std::atomic_size_t next{};
    std::atomic_bool stop{};
    std::mutex mutex;
    Outcome result = Outcome::Done;
    const auto work = [&](Net::Client& client)
    {
        for (std::size_t index = next++; index < pieces.size() && !stop.load(std::memory_order_acquire); index = next++)
        {
            std::string reason;
            const Outcome outcome = pieces[index].store->Fetch(client, pieces[index].range, &done, cancel, reason);
            if (outcome == Outcome::Done)
                continue;
            stop.store(true, std::memory_order_release);
            std::lock_guard guard(mutex);
            if (result != Outcome::Done)
                continue;
            result = outcome;
            failed = pieces[index].store;
            error = outcome == Outcome::NoRanges ? "the server does not answer ranged requests" : reason;
        }
    };
    // The calling thread is the first of them.
    const std::size_t connections = std::clamp<std::size_t>(pieces.size(), 1, Connections);
    std::shared_ptr<void> workers = ContentSync::StartWorkers(connections - 1, [&]
    {
        Net::Client client = AssetClient();
        work(client);
    });
    work(m_client);
    workers.reset();
    return result;
}

// Whether there may be another way than the one that failed.
bool UpdateFiles::Avoid(Outcome outcome, const RangeStore* failed)
{
    if (outcome == Outcome::NoRanges)
        return std::exchange(m_ranged, false);
    if (outcome != Outcome::NotFound && outcome != Outcome::Refused)
        return false;
    if (std::ranges::any_of(m_packs, [&](const std::unique_ptr<RangeStore>& pack) { return pack.get() == failed; }))
        return m_gone.emplace(failed, outcome).second;
    // The release itself is refused as well: it is not the packs, and the next time they are asked again.
    m_again = std::erase_if(m_gone, [](const auto& gone) { return gone.second == Outcome::Refused; }) != 0;
    return false;
}

Outcome UpdateFiles::Fetch(std::span<File> files, Progress progress, const std::stop_token& cancel, std::string& error)
{
    while (true)
    {
        RangeStore* failed = nullptr;
        const bool again = std::exchange(m_again, false);
        const Outcome outcome = again ? Outcome::Refused : Load(Needs(files), progress.done, cancel, failed, error);
        if (outcome == Outcome::Done)
            return outcome;
        const std::uint64_t before = Missing(files);
        if (!again && !Avoid(outcome, failed))
            return outcome;
        Choose(files, cancel);
        progress.total.fetch_add(Missing(files) - before, std::memory_order_acq_rel);
    }
}

Outcome UpdateFiles::FetchAgain(File& file, bool archive, Progress progress, const std::stop_token& cancel, std::string& error)
{
    for (const Need& need : Needs(file))
        need.store->Forget(need.range);
    if (file.how == File::How::Copy)
    {
        // It is not the content it was.
        m_held.erase(file.sha256);
        Choose({&file, 1}, cancel);
    }
    if (archive)
        file.how = File::How::Record;
    progress.total.fetch_add(Missing({&file, 1}), std::memory_order_acq_rel);
    return Fetch({&file, 1}, progress, cancel, error);
}

Outcome UpdateFiles::FetchWhole(RangeStore& archive, std::atomic<std::uint64_t>& done, const std::stop_token& cancel,
    std::string& error)
{
    while (true)
    {
        RangeStore* failed = nullptr;
        const Outcome outcome = Load({{&archive, {0, archive.Size()}}}, done, cancel, failed, error);
        if (outcome != Outcome::NoRanges || !m_ranged)
            return outcome;
        m_ranged = false;
    }
}

bool UpdateFiles::MakeCopy(const File& file, const Sink& sink, std::string& error) const
{
    std::ifstream input;
    if (const auto held = m_held.find(file.sha256); held != m_held.end())
        input.open(held->second, std::ios::binary);
    return copy_part(input, 0, file.size, sink, error);
}

bool UpdateFiles::MakeRoute(const File& file, const Sink& sink, std::string& error) const
{
    const UpdatePack::Record& first = *file.route.records.front();
    if (file.route.records.size() == 1 && first.way == UpdatePack::Way::Whole)
        return UpdatePack::UnpackWhole(first, [&](const Sink& feed)
        { return Store(first.source)->Read({first.offset, first.offset + first.packed}, feed); }, sink);

    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> base;
    std::vector<std::uint8_t> output;
    for (const UpdatePack::Record* const record : file.route.records)
    {
        if (record->way != UpdatePack::Way::Whole && record == &first)
        {
            const auto held = m_held.find(record->from);
            if (held == m_held.end() || !read_whole(held->second, base))
            {
                error = "an installed file could not be read";
                return false;
            }
        }
        output.clear();
        if (!Store(record->source)->Read({record->offset, record->offset + record->packed}, data) ||
            !UpdatePack::Make(*record, data, base, output, error))
            return false;
        base.swap(output);
    }
    return sink(base.data(), base.size());
}

bool UpdateFiles::MakeChunks(const File& file, const Sink& sink, std::string& error) const
{
    std::ifstream base;
    if (!file.plan.bases.empty())
        base.open(file.plan.bases.front(), std::ios::binary);
    for (const ContentChunks::Segment& segment : file.plan.segments)
    {
        if (!segment.Remote())
        {
            if (!copy_part(base, segment.baseOffset, segment.length, sink, error))
                return false;
            continue;
        }
        const ByteRange range = UpdatePack::FramesOf(*file.chunks, segment);
        UpdatePack::Frames frames(*file.chunks, range);
        if (!Store(file.table->source)->Read(range, [&](const std::uint8_t* data, std::size_t size)
            {
                return frames.Feed({data, size}, [&](const ContentChunks::Chunk&, UpdatePack::Bytes content)
                { return sink(content.data(), content.size()); });
            }))
        {
            if (frames.Damaged())
                error = "a chunk of the update pack is damaged";
            return false;
        }
    }
    return true;
}

bool UpdateFiles::Make(const File& file, const Sink& sink, std::string& error) const
{
    error.clear();
    Net::Sha256 digest;
    const Sink checked = [&](const std::uint8_t* data, std::size_t size)
    {
        digest.Append(data, size);
        return sink(data, size);
    };
    const bool made = file.how == File::How::Copy ? MakeCopy(file, checked, error) :
        file.how == File::How::Route              ? MakeRoute(file, checked, error) :
                                                    MakeChunks(file, checked, error);
    if (made && digest.Finish() == file.sha256)
        return true;
    if (error.empty())
        error = file.name + " did not come out as the release has it";
    return false;
}

bool UpdateFiles::ReadRecord(const RangeStore& archive, ByteRange data, bool deflated, std::uint64_t size,
    const std::string& sha256, const Sink& raw, const Sink& plain)
{
    Net::Sha256 digest;
    Inflater inflater;
    std::uint64_t unpacked = 0;
    const auto take = [&](const std::uint8_t* bytes, std::size_t length)
    {
        unpacked += length;
        digest.Append(bytes, length);
        return unpacked <= size && (!plain || plain(bytes, length));
    };
    return archive.Read(data, [&](const std::uint8_t* bytes, std::size_t length)
    {
        return (!raw || raw(bytes, length)) && (deflated ? inflater.Feed(bytes, length, take) : take(bytes, length));
    }) && (!deflated || inflater.Ended()) && unpacked == size && digest.Finish() == sha256;
}
