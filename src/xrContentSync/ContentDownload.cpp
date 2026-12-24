// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ContentDownload.h"

#include "ContentChunks.h"
#include "ContentHash.h"
#include "ContentState.h"
#include "HttpClient.h"
#include "UpdatePack.h"

#include <algorithm>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
// std::min / std::max are used throughout; the windows.h macros of the same name would
// swallow them.
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace
{
const std::atomic_bool g_never{};

constexpr DWORD TransferBuffer = 1024 * 1024;

// A resume rewinds this far before continuing. The last write before an interruption is the
// one most likely to be short or torn, and re-fetching a megabyte is cheaper than discovering
// at the end of a 300 MB download that the hash does not match.
constexpr std::uint64_t ResumeRewind = 1024 * 1024;

// How often the progress is told.
constexpr DWORD ProgressPollMs = 400;

// A rebuild from chunks fetched as they lie in the bundle is taken only when it saves a real share
// of it. Past this the one streaming request is simpler and barely larger.
constexpr double ChunkWorthRatio = 0.8;

// How much of a pack is asked for first: its index, and the chunk table of a bundle that is not large.
constexpr std::uint64_t FirstPackBytes = 64 * 1024;

// "Could not be written" alone has already cost a field diagnosis: it covers a full disk, a part
// file another process holds open and a directory that is not there alike, and only the OS
// code tells them apart. Call it straight after the failing call, before anything else runs.
std::string with_last_error(const char* message)
{
    const DWORD code = GetLastError();
    std::string result(message);
    if (code)
        result += " (Windows error " + std::to_string(code) + ")";
    return result;
}

struct Shared
{
    std::mutex mutex;
    std::size_t next{};
    std::size_t running{};
    std::uint64_t done{};
    std::uint64_t total{};
    bool failed{};
    std::string error;
};

void credit(Shared& shared, std::uint64_t bytes)
{
    std::lock_guard guard(shared.mutex);
    shared.done += bytes;
}

void debit(Shared& shared, std::uint64_t bytes)
{
    std::lock_guard guard(shared.mutex);
    shared.done -= std::min(shared.done, bytes);
}
}

namespace ContentDownload
{
namespace
{
// What the transfer loop needs to know about the bundle it is fetching: a named file of a known
// size and hash, published under a release tag.
struct Asset
{
    std::string name;
    std::string hash;
    std::string releaseTag;
    std::uint64_t size{};
};

// One job: a bundle, and what it needs to be made from chunks when that pays - the published table
// of them and the revisions of its slot this installation already holds.
struct Work
{
    Asset bundle;
    // Without places the chunks are fetched as they lie in the bundle itself.
    std::shared_ptr<const UpdatePack::Chunks> chunks;
    std::uint64_t packSize{};
    std::vector<std::filesystem::path> bases;
    // What this job is expected to move over the network, for the progress total.
    std::uint64_t expected{};
};

std::wstring asset_url(const Options& options, const std::string& releaseTag, const std::string& name)
{
    std::string base = options.qaBaseUrl.empty()
        ? "https://github.com/" + options.repo + "/releases/download"
        : options.qaBaseUrl;
    if (!base.empty() && base.back() == '/')
        base.pop_back();
    return HttpClient::Widen(base + "/" + releaseTag + "/" + name);
}

// A small asset, whole, into memory.
HttpClient::Outcome fetch_small(HttpClient::Session& session, const std::wstring& url, std::size_t limit,
    std::vector<std::uint8_t>& body, const std::atomic_bool& cancel, std::string& error)
{
    body.clear();
    HttpClient::Asset asset{url};
    const HttpClient::Outcome outcome = HttpClient::FetchRange(session, asset, 0, limit, [&](const std::uint8_t* data, std::size_t size)
    {
        body.insert(body.end(), data, data + size);
        return true;
    }, cancel, error);
    if (outcome != HttpClient::Outcome::Done || asset.size <= limit)
        return outcome;
    error = "the asset is larger than expected";
    return HttpClient::Outcome::Rejected;
}

// The revisions of a bundle's slot this installation holds: every bundle-shaped file in
// database\ with the same group and shard, whatever its hash - including a damaged copy under
// the wanted name, most of which is usually still right.
std::vector<std::filesystem::path> slot_bases(const ContentPaths::Layout& paths, const std::string& bundleName)
{
    std::vector<std::filesystem::path> bases;
    ContentManifest::BundleName wanted;
    if (!ContentManifest::SplitBundleName(bundleName, wanted))
        return bases;

    std::error_code scanError;
    std::filesystem::directory_iterator entry(paths.Database(), scanError);
    const std::filesystem::directory_iterator last;
    while (!scanError && entry != last)
    {
        std::error_code entryError;
        const std::string name = entry->path().filename().string();
        ContentManifest::BundleName parts;
        if (entry->is_regular_file(entryError) && !entryError && ContentManifest::SplitBundleName(name, parts) &&
            parts.group == wanted.group && parts.shard == wanted.shard)
        {
            if (name == bundleName)
                bases.insert(bases.begin(), entry->path());
            else
                bases.push_back(entry->path());
        }
        entry.increment(scanError);
    }

    // Revisions an earlier commit retired into the cache. There they are named by their hash
    // alone; the state file still says which bundle a hash was, because it records every bundle
    // a pass has read. A client before 1.6.0 retires the old revisions even when the new ones did
    // not arrive, so after such an update this is where the bases are.
    for (const auto& [known, record] : ContentState::LoadCache(paths.State()))
    {
        ContentManifest::BundleName parts;
        const std::filesystem::path retired = paths.Cache() / record.hash;
        std::error_code sizeError;
        if (known != bundleName && ContentManifest::SplitBundleName(known, parts) && parts.group == wanted.group &&
            parts.shard == wanted.shard && ContentManifest::IsSha256Hex(record.hash) &&
            std::filesystem::file_size(retired, sizeError) == record.size && !sizeError &&
            std::ranges::find(bases, retired) == bases.end())
        {
            bases.push_back(retired);
        }
    }
    return bases;
}

// Where a resumed transfer would start, the same arithmetic fetch_one uses.
std::uint64_t resume_offset(const ContentPaths::Layout& paths, const Asset& asset)
{
    std::error_code error;
    const std::filesystem::path part = paths.Cache() / (asset.hash + ".part");
    const std::uint64_t size = std::filesystem::exists(part, error) ? std::filesystem::file_size(part, error) : 0;
    if (error || size >= asset.size)
        return 0;
    return size > ResumeRewind ? size - ResumeRewind : 0;
}

// What the plan fetches: the frames of the chunks it lacks, or the chunks as they lie in the bundle.
std::uint64_t remote_bytes(const UpdatePack::Chunks& chunks, const ContentChunks::Plan& plan)
{
    if (chunks.places.empty())
        return plan.remoteBytes;
    std::uint64_t bytes = 0;
    for (const ContentChunks::Segment& segment : plan.segments)
    {
        if (!segment.Remote())
            continue;
        const ByteRange frames = UpdatePack::FramesOf(chunks, segment);
        bytes += frames.end - frames.begin;
    }
    return bytes;
}

bool worth(const UpdatePack::Chunks& chunks, const ContentChunks::Plan& plan, std::uint64_t rest)
{
    const std::uint64_t bytes = remote_bytes(chunks, plan);
    return chunks.places.empty() ? bytes < ChunkWorthRatio * static_cast<double>(rest) : bytes < rest;
}

// The chunk table of the pack published beside a bundle (UpdatePack.h). NotFound is the answer of a
// bundle published before there were packs.
HttpClient::Outcome read_pack(HttpClient::Session& session, const Asset& bundle, const Options& options,
    UpdatePack::Chunks& chunks, std::uint64_t& packSize, const std::atomic_bool& cancel, std::string& error)
{
    using HttpClient::Outcome;
    HttpClient::Asset asset{asset_url(options, bundle.releaseTag, UpdatePack::Name(bundle.name))};
    std::vector<std::uint8_t> bytes;
    // The pack from its beginning to `end`, as far as it is not here yet.
    const auto read_to = [&](std::uint64_t end)
    {
        if (bytes.size() >= end)
            return Outcome::Done;
        return HttpClient::FetchRange(session, asset, bytes.size(), end, [&](const std::uint8_t* data, std::size_t size)
        {
            bytes.insert(bytes.end(), data, data + size);
            return true;
        }, cancel, error);
    };

    if (const Outcome outcome = read_to(FirstPackBytes); outcome != Outcome::Done)
        return outcome;
    packSize = asset.size;
    error = "the pack is damaged";
    std::uint32_t packed = 0;
    std::uint32_t unpacked = 0;
    if (!UpdatePack::ParseHead(bytes, packed, unpacked) || packed > packSize - UpdatePack::HeadBytes)
        return Outcome::Rejected;
    if (const Outcome outcome = read_to(UpdatePack::HeadBytes + static_cast<std::uint64_t>(packed)); outcome != Outcome::Done)
        return outcome;
    UpdatePack::Index index;
    if (!UpdatePack::ParseIndex(UpdatePack::Bytes(bytes).subspan(UpdatePack::HeadBytes, packed), unpacked, packSize, index, error))
        return Outcome::Rejected;
    const auto record = std::ranges::find_if(index.records, [&](const UpdatePack::Record& candidate)
    {
        return candidate.way == UpdatePack::Way::Chunks && !candidate.source && candidate.target == bundle.hash &&
            candidate.size == bundle.size && candidate.packed <= ContentChunks::MaximumMapBytes &&
            candidate.offset <= ContentChunks::MaximumMapBytes;
    });
    if (record == index.records.end())
    {
        error = "the pack describes another file";
        return Outcome::Rejected;
    }
    if (const Outcome outcome = read_to(record->offset + record->packed); outcome != Outcome::Done)
        return outcome;
    const auto table = UpdatePack::Bytes(bytes).subspan(static_cast<std::size_t>(record->offset), static_cast<std::size_t>(record->packed));
    return UpdatePack::ParseChunks(*record, table, packSize, chunks, error) ? Outcome::Done : Outcome::Rejected;
}

// The chunk map every release publishes, for a bundle that has no pack.
bool read_map(HttpClient::Session& session, const Asset& bundle, const Options& options, ContentChunks::Map& map,
    const std::atomic_bool& cancel, std::string& error)
{
    std::vector<std::uint8_t> bytes;
    const std::wstring url = asset_url(options, bundle.releaseTag, ContentChunks::MapName(bundle.name));
    if (fetch_small(session, url, static_cast<std::size_t>(ContentChunks::MaximumMapBytes), bytes, cancel, error) !=
            HttpClient::Outcome::Done ||
        !ContentChunks::ParseMap(bytes.data(), bytes.size(), map, error))
        return false;
    if (map.targetHash == bundle.hash && map.targetSize == bundle.size)
        return true;
    error = "it describes another file";
    return false;
}

// Works out how the bundle is made and what that is expected to download. A missing or unusable
// table is not an error: the bundle is then fetched as it is.
void prepare(Work& item, HttpClient::Session& session, const ContentPaths::Layout& paths, const Options& options,
    const std::atomic_bool& cancel)
{
    const Asset& bundle = item.bundle;
    const auto log = [&](const std::string& line)
    {
        if (options.onLog && !cancel.load(std::memory_order_acquire))
            options.onLog(bundle.name + ": " + line);
    };
    const std::uint64_t from = resume_offset(paths, bundle);
    item.expected = bundle.size - from;
    item.bases = slot_bases(paths, bundle.name);

    std::string error;
    auto chunks = std::make_shared<UpdatePack::Chunks>();
    const HttpClient::Outcome pack = read_pack(session, bundle, options, *chunks, item.packSize, cancel, error);
    if (pack != HttpClient::Outcome::Done)
    {
        if (pack != HttpClient::Outcome::NotFound)
            log("no pack (" + error + ")");
        *chunks = {};
        // Nothing here to save by it.
        if (item.bases.empty())
            return;
        if (!read_map(session, bundle, options, chunks->map, cancel, error))
        {
            log("no chunk map (" + error + "), fetching it whole");
            return;
        }
    }

    ContentChunks::Plan plan;
    if (!ContentChunks::PlanTarget(chunks->map, item.bases, from, plan, cancel, error) ||
        !worth(*chunks, plan, bundle.size - from))
        return;
    item.expected = remote_bytes(*chunks, plan);
    item.chunks = std::move(chunks);
    log(std::to_string(plan.localBytes) + " byte(s) already here, " + std::to_string(item.expected) + " to fetch in " +
        std::to_string(plan.ranges) + " range(s)");
}

enum class Rebuild
{
    Done,
    Fallback, // the bytes so far are good; finish the rest by streaming
    Failed    // keep the part for a resume, report the error
};

// The part file as it grows: every byte goes into the running digest as well, in target order, so a
// part left by an interrupted transfer is a prefix like any other and any way goes on from it.
struct Part
{
    HANDLE file{INVALID_HANDLE_VALUE};
    ContentHash::Stream digest;
    std::uint64_t offset{};

    bool Write(const std::uint8_t* data, std::size_t size, std::string& error)
    {
        DWORD written = 0;
        if (!WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) || written != size || !digest.Append(data, size))
        {
            error = with_last_error("the content cache could not be written");
            return false;
        }
        offset += size;
        return true;
    }

    // Cuts the file at `offset`, where the next byte goes.
    void Settle() const
    {
        LARGE_INTEGER seek{};
        seek.QuadPart = static_cast<LONGLONG>(offset);
        SetFilePointerEx(file, seek, nullptr, FILE_BEGIN);
        SetEndOfFile(file);
    }
};

// Writes the target from the part's end to its own: runs the installation already has are copied
// out of the base files, the rest is fetched by range, out of the pack or the bundle itself.
Rebuild rebuild(const ContentChunks::Plan& plan, const Work& item, HttpClient::Asset& bundle, HttpClient::Asset& pack,
    Part& part, HttpClient::Session& session, const std::function<void(std::size_t)>& arrived,
    const std::atomic_bool& cancel, std::string& error)
{
    std::vector<std::uint8_t> buffer;
    const UpdatePack::Chunks& chunks = *item.chunks;
    for (const ContentChunks::Segment& segment : plan.segments)
    {
        if (cancel.load(std::memory_order_acquire))
        {
            error = "cancelled";
            return Rebuild::Failed;
        }
        if (segment.targetOffset != part.offset)
        {
            error = "the rebuild plan does not continue where the part ends";
            return Rebuild::Fallback;
        }

        if (!segment.Remote())
        {
            const HANDLE base = CreateFileW(plan.bases[segment.base].c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (base == INVALID_HANDLE_VALUE)
                return Rebuild::Fallback;
            LARGE_INTEGER seek{};
            seek.QuadPart = static_cast<LONGLONG>(segment.baseOffset);
            bool ok = SetFilePointerEx(base, seek, nullptr, FILE_BEGIN) != FALSE;
            buffer.resize(TransferBuffer);
            for (std::uint64_t left = segment.length; ok && left;)
            {
                DWORD read = 0;
                const DWORD want = static_cast<DWORD>(std::min<std::uint64_t>(left, TransferBuffer));
                ok = ReadFile(base, buffer.data(), want, &read, nullptr) && read == want;
                if (ok && !part.Write(buffer.data(), read, error))
                {
                    CloseHandle(base);
                    return Rebuild::Failed;
                }
                left -= read;
            }
            CloseHandle(base);
            // A base that changed under the plan is not an error worth stopping for: the bytes
            // written so far are hashed with the rest, and streaming finishes the job.
            if (!ok)
                return Rebuild::Fallback;
            continue;
        }

        bool written = true;
        HttpClient::Outcome outcome{};
        if (chunks.places.empty())
        {
            outcome = HttpClient::FetchRange(session, bundle, part.offset, segment.targetOffset + segment.length,
                [&](const std::uint8_t* data, std::size_t size)
            {
                written = part.Write(data, size, error);
                if (written)
                    arrived(size);
                return written;
            }, cancel, error);
        }
        else
        {
            const ByteRange frames = UpdatePack::FramesOf(chunks, segment);
            std::size_t chunk = static_cast<std::size_t>(std::ranges::lower_bound(chunks.places, frames.begin) - chunks.places.begin());
            std::vector<std::uint8_t> frame;
            buffer.resize(ContentChunks::MaximumChunk);
            outcome = HttpClient::FetchRange(session, pack, frames.begin, frames.end, [&](const std::uint8_t* data, std::size_t size)
            {
                arrived(size);
                while (size)
                {
                    const std::size_t length = static_cast<std::size_t>(chunks.places[chunk + 1] - chunks.places[chunk]);
                    const std::size_t take = std::min(size, length - frame.size());
                    frame.insert(frame.end(), data, data + take);
                    data += take;
                    size -= take;
                    if (frame.size() != length)
                        break;
                    const ContentChunks::Chunk& target = chunks.map.chunks[chunk++];
                    const std::span out(buffer.data(), target.length);
                    if (!UpdatePack::Unpack(frame, out))
                    {
                        error = "a chunk of the pack is damaged";
                        return false;
                    }
                    frame.clear();
                    // Of the chunk the part ends in, what the part has is here already.
                    const std::size_t skip = static_cast<std::size_t>(part.offset - target.offset);
                    written = part.Write(out.data() + skip, out.size() - skip, error);
                    if (!written)
                        return false;
                }
                return true;
            }, cancel, error);
        }
        switch (outcome)
        {
        case HttpClient::Outcome::Done: break;
        case HttpClient::Outcome::Cancelled:
        case HttpClient::Outcome::Failed: return Rebuild::Failed;
        // The server has no ranges or no pack, or the pack is wrong: the bundle itself is left.
        default: return written ? Rebuild::Fallback : Rebuild::Failed;
        }
    }
    return Rebuild::Done;
}

// One bundle, start to finish: resume if there is a usable part, otherwise from zero; make it from
// chunks where that pays, stream the rest; verify; publish into the cache under its hash.
bool fetch_one(const Work& item, HttpClient::Session& session, const ContentPaths::Layout& paths,
    const Options& options, const std::atomic_bool& cancel, Shared& shared, std::string& error)
{
    const Asset& bundle = item.bundle;
    const std::filesystem::path partPath = paths.Cache() / (bundle.hash + ".part");
    const std::filesystem::path finished = paths.Cache() / bundle.hash;
    HttpClient::Asset source{asset_url(options, bundle.releaseTag, bundle.name), bundle.size};
    HttpClient::Asset pack{asset_url(options, bundle.releaseTag, UpdatePack::Name(bundle.name)), item.packSize};

    // A mismatch after a complete transfer is worth exactly one retry from scratch: a truncated
    // proxy response is plausible, the same wrong bytes twice is not, and looping on it would
    // burn the player's bandwidth forever. The retry streams the whole bundle - if a rebuild
    // produced the wrong bytes, a second rebuild would only produce them again.
    for (unsigned restart = 0; restart < 2; ++restart)
    {
        Part part;
        if (!part.digest.Open())
        {
            error = "the hashing provider could not start";
            return false;
        }

        std::error_code fsError;
        const std::uint64_t partSize = std::filesystem::exists(partPath, fsError)
            ? std::filesystem::file_size(partPath, fsError)
            : 0;

        if (!fsError && partSize >= bundle.size)
        {
            // A part that is already long enough is usually the finished file from a run that
            // died between the last write and the rename. One local hash is far cheaper than
            // re-fetching hundreds of megabytes to discover the same thing.
            if (ContentHash::File(partPath.wstring(), cancel) == bundle.hash)
            {
                std::error_code renameError;
                std::filesystem::rename(partPath, finished, renameError);
                if (!renameError)
                    return true;
            }
        }
        else if (!fsError && partSize > ResumeRewind)
        {
            // Rewind past the last write, which is the one most likely to be short or torn,
            // and re-feed what is kept so the running digest covers the whole file. That read
            // is the proof: bytes that cannot be read back are not bytes to resume from.
            const std::uint64_t keep = partSize - ResumeRewind;
            std::filesystem::resize_file(partPath, keep, fsError);
            ContentHash::Stream resumed;
            if (!fsError && resumed.Open())
            {
                std::vector<char> buffer(TransferBuffer);
                std::ifstream kept(partPath, std::ios::binary);
                std::uint64_t fed = 0;
                while (fed != keep && !cancel.load(std::memory_order_acquire) &&
                    (kept.read(buffer.data(), static_cast<std::streamsize>(buffer.size())), kept.gcount()) &&
                    resumed.Append(buffer.data(), static_cast<std::size_t>(kept.gcount())))
                    fed += static_cast<std::uint64_t>(kept.gcount());
                if (fed == keep)
                {
                    part.digest = std::move(resumed);
                    part.offset = keep;
                }
            }
        }

        if (cancel.load(std::memory_order_acquire))
        {
            // Cancelled while examining the part. Leave it alone - it is the resume state, and
            // deleting it here would turn a pause into a discard.
            error = "cancelled";
            return false;
        }

        std::error_code createError;
        std::filesystem::create_directories(paths.Cache(), createError);
        part.file = CreateFileW(partPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
            part.offset ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (part.file == INVALID_HANDLE_VALUE)
        {
            error = with_last_error("the content cache could not be written");
            return false;
        }
        part.Settle();

        // Bytes this pass has already reported as progress. A restart gives them back, so the
        // bar cannot climb past the total on a retry.
        std::uint64_t credited = 0;
        const auto arrived = [&](std::size_t size)
        {
            credited += size;
            credit(shared, size);
        };

        Rebuild made = Rebuild::Fallback;
        ContentChunks::Plan plan;
        std::string planError;
        if (!restart && item.chunks &&
            ContentChunks::PlanTarget(item.chunks->map, item.bases, part.offset, plan, cancel, planError) &&
            worth(*item.chunks, plan, bundle.size - part.offset))
        {
            made = rebuild(plan, item, source, pack, part, session, arrived, cancel, error);
            if (made == Rebuild::Fallback && options.onLog)
                options.onLog(bundle.name + ": the rebuild from chunks stopped (" + error + "), streaming the rest");
        }
        bool restarted = false;
        if (made == Rebuild::Fallback)
        {
            const HttpClient::Outcome outcome = HttpClient::FetchRange(session, source, part.offset, bundle.size,
                [&](const std::uint8_t* data, std::size_t size)
            {
                if (!part.Write(data, size, error))
                    return false;
                arrived(size);
                return true;
            }, cancel, error);
            made = outcome == HttpClient::Outcome::Done ? Rebuild::Done : Rebuild::Failed;
            // A server that knows only whole assets has nothing to add to a part.
            restarted = outcome == HttpClient::Outcome::NoRanges;
        }

        CloseHandle(part.file);
        if (cancel.load(std::memory_order_acquire))
        {
            error = "cancelled";
            return false;
        }
        if (made != Rebuild::Done && !restarted)
            return false;

        // The logical counter says the transfer is complete; the file on disk is the thing
        // that actually has to be. A length that disagrees means a write went somewhere the
        // digest did not follow, and the hash below would then vouch for bytes the file does
        // not contain.
        std::error_code lengthError;
        if (!restarted && std::filesystem::file_size(partPath, lengthError) == bundle.size && !lengthError &&
            part.digest.Finish() == bundle.hash)
        {
            std::error_code moveError;
            std::filesystem::rename(partPath, finished, moveError);
            if (moveError)
                error = "the downloaded bundle could not be published into the cache";
            return !moveError;
        }

        std::error_code removeError;
        std::filesystem::remove(partPath, removeError);
        debit(shared, credited);
        if (!restarted)
            error = "the downloaded bundle did not match its hash";
        if (options.onLog)
            options.onLog(bundle.name + ": " + error + ", starting over");
    }
    return false;
}

std::vector<Work> collect_work(const ContentResolver::Plan& plan)
{
    std::vector<Work> work;
    for (const ContentResolver::Job& job : plan.jobs)
    {
        if (job.cached)
            continue;

        Work item;
        item.bundle = {job.bundle.name, job.bundle.hash, job.bundle.releaseTag, job.bundle.size};
        work.push_back(std::move(item));
    }
    return work;
}

// Works out every job's download before any of them starts, so the total the player sees is the
// one that will actually move. Several workers, because a rebuild's plan reads the bases it
// rebuilds from, and that is disk time worth overlapping.
bool prepare_all(std::vector<Work>& work, const ContentPaths::Layout& paths, const Options& options,
    const std::atomic_bool& cancel)
{
    std::atomic_size_t next{};
    const unsigned threads = std::max(1u, std::min(options.concurrency, static_cast<unsigned>(work.size())));
    std::atomic_uint running{threads};
    std::vector<std::thread> workers;
    for (unsigned index = 0; index < threads; ++index)
    {
        workers.emplace_back([&]
        {
            HttpClient::Session session;
            for (std::size_t item = next++; item < work.size() && !cancel.load(std::memory_order_acquire); item = next++)
                prepare(work[item], session, paths, options, cancel);
            --running;
        });
    }
    // The same heartbeat as the transfer: the installer's stall detector watches the progress
    // file, and cutting a large base takes seconds.
    while (true)
    {
        if (options.onProgress)
        {
            Progress progress;
            progress.planning = true;
            options.onProgress(progress);
        }
        if (!running.load())
            break;
        Sleep(ProgressPollMs);
    }
    for (std::thread& worker : workers)
        worker.join();
    return !cancel.load(std::memory_order_acquire);
}
}

std::string QaBaseUrl()
{
    wchar_t value[512]{};
    const DWORD length =
        GetEnvironmentVariableW(L"DAR_QA_CONTENT_BASE", value, static_cast<DWORD>(std::size(value)));
    if (!length || length >= std::size(value))
        return {};

    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256]{};
    wchar_t user[256]{};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUserName = user;
    parts.dwUserNameLength = static_cast<DWORD>(std::size(user));
    if (!WinHttpCrackUrl(value, length, 0, &parts))
        return {};
    if (parts.nScheme != INTERNET_SCHEME_HTTP || user[0])
        return {};
    if (_wcsicmp(host, L"127.0.0.1") != 0 && _wcsicmp(host, L"localhost") != 0 &&
        _wcsicmp(host, L"::1") != 0)
        return {};

    // Rebuilt from what was parsed rather than echoed back, so nothing the parser ignored can
    // ride along into the URL the downloader builds.
    return "http://" + HttpClient::Narrow(host) + ":" + std::to_string(parts.nPort);
}

std::uint64_t Estimate(const ContentResolver::Plan& plan, const ContentPaths::Layout& paths, const Options& options)
{
    const std::atomic_bool& cancel = options.cancel ? *options.cancel : g_never;
    std::vector<Work> work = collect_work(plan);
    Options quiet = options;
    quiet.onProgress = nullptr;
    prepare_all(work, paths, quiet, cancel);
    std::uint64_t total = 0;
    for (const Work& item : work)
        total += item.expected;
    return total;
}

Result Fetch(const ContentResolver::Plan& plan, const ContentPaths::Layout& paths, const Options& options)
{
    Result result;
    const std::atomic_bool& cancel = options.cancel ? *options.cancel : g_never;

    std::vector<Work> work = collect_work(plan);
    if (work.empty())
    {
        result.ok = true;
        return result;
    }
    if (!prepare_all(work, paths, options, cancel))
    {
        result.error = "cancelled";
        return result;
    }

    Shared shared;
    for (const Work& item : work)
        shared.total += item.expected;

    const unsigned threads = std::max(1u, std::min(options.concurrency, static_cast<unsigned>(work.size())));
    shared.running = threads;
    std::vector<std::thread> workers;
    workers.reserve(threads);

    for (unsigned index = 0; index < threads; ++index)
    {
        workers.emplace_back([&]
        {
            HttpClient::Session session;
            while (true)
            {
                const Work* item = nullptr;
                {
                    std::lock_guard guard(shared.mutex);
                    if (shared.failed || shared.next >= work.size())
                    {
                        --shared.running;
                        return;
                    }
                    item = &work[shared.next++];
                }
                if (cancel.load(std::memory_order_acquire))
                {
                    std::lock_guard guard(shared.mutex);
                    --shared.running;
                    return;
                }

                std::string error;
                if (options.onLog)
                    options.onLog("fetching " + item->bundle.name);
                const bool ok = fetch_one(*item, session, paths, options, cancel, shared, error);
                if (!ok)
                    error = item->bundle.name + ": " + (error.empty() ? "download failed" : error);

                if (!ok)
                {
                    std::lock_guard guard(shared.mutex);
                    if (!shared.failed)
                    {
                        shared.failed = true;
                        shared.error = error;
                    }
                    --shared.running;
                    return;
                }
            }
        });
    }

    // The progress pump runs on the calling thread so the caller's file writes and UI updates
    // stay on one thread and need no locking of their own. It keeps running until the last
    // worker is gone, cancellation included: the installer's stall detector watches the
    // progress file's timestamp, and going quiet while the workers wind down would look
    // exactly like a fetcher that died.
    while (true)
    {
        bool running = false;
        Progress progress;
        {
            std::lock_guard guard(shared.mutex);
            progress.done = shared.done;
            progress.total = shared.total;
            // Keyed on live workers, not on bytes: a fallback from a rebuild to streaming moves
            // more than was planned, and a retry gives bytes back.
            running = shared.running != 0;
        }
        if (options.onProgress)
            options.onProgress(progress);
        if (!running)
            break;
        Sleep(ProgressPollMs);
    }

    for (std::thread& worker : workers)
        worker.join();

    {
        std::lock_guard guard(shared.mutex);
        result.fetched = shared.done;
        result.ok = !shared.failed;
        result.error = shared.error;
    }
    if (cancel.load(std::memory_order_acquire))
    {
        result.ok = false;
        result.error = "cancelled";
    }
    return result;
}
}
