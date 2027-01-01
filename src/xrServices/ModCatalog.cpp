// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "ModCatalog.h"

#include "GameClient.h"
#include "KeyStore.h"
#include "Mirrors.h"
#include "ModUpdateService.h"

#include "xrCore/DiskFiles.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Threading/OwnThread.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/XMS/xms_catalog.h"
#include "xrCore/XMS/xms_core.h"
#include "xrNet/Encoding.h"
#include "xrNet/Hash.h"
#include "xrNet/Json.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace
{
using ModCatalog::Entry;
using ModCatalog::PostFailure;
using ModCatalog::PostState;
using ModCatalog::Snapshot;
using ModCatalog::Status;
using ModCatalog::Trouble;
using ModCatalog::Verdict;

constexpr size_t CardsLimit = 16 * 1024 * 1024;
constexpr size_t SmallFileLimit = 4 * 1024 * 1024;
constexpr size_t ThumbnailLimit = 180 * 1024;

// One mirror of several: the next one is asked beside it long before these run out.
constexpr Net::Timeouts MirrorTimeouts{std::chrono::seconds(5), std::chrono::seconds(10), std::chrono::seconds(10), std::chrono::seconds(20)};

// ---- text ----------------------------------------------------------------------------------------

std::string_view trim(std::string_view text) { return Net::Trim(text, " \t\r\n"); }

bool is_hex64(std::string_view text)
{
    return text.size() == 64 && std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// one line, the rest of the text behind it
std::string_view next_line(std::string_view& text)
{
    const size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
    return line;
}

std::string_view next_field(std::string_view& line)
{
    while (!line.empty() && line.front() == ' ')
        line.remove_prefix(1);
    const size_t space = line.find(' ');
    const std::string_view field = line.substr(0, space);
    line.remove_prefix(space == std::string_view::npos ? line.size() : space + 1);
    return field;
}

// Review text is shown as plain text: no control characters but line breaks, no UI colour codes.
xr_string plain_text(std::string_view text, bool lineBreaks)
{
    xr_string out;
    out.reserve(text.size());
    for (size_t i = 0; i != text.size(); ++i)
    {
        const u8 c = static_cast<u8>(text[i]);
        if (c == '\n' && lineBreaks)
            out += '\n';
        else if (c == '%' && i + 1 < text.size() && text[i + 1] == 'c')
            ++i;
        else if (c >= 0x20 && c != 0x7F)
            out += static_cast<char>(c);
        else if (c == '\t')
            out += ' ';
    }
    return out;
}

xr_string now_utc()
{
    return xr_string(std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())));
}

xr_string date_of_unix(u64 seconds)
{
    const std::chrono::sys_seconds time{std::chrono::seconds(seconds)};
    const std::chrono::year_month_day date(std::chrono::floor<std::chrono::days>(time));
    return date.ok() ? xr_string(std::format("{:%F}", date)) : xr_string();
}

// ---- files ---------------------------------------------------------------------------------------

std::filesystem::path cache_path(std::string_view name)
{
    return DiskPath(XMS::Catalog::CacheRoot().c_str()) / name;
}

bool read_file(const std::filesystem::path& path, size_t limit, xr_string& out)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > limit)
        return false;
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    out.assign(static_cast<size_t>(size), '\0');
    file.read(out.data(), static_cast<std::streamsize>(size));
    return static_cast<u64>(file.gcount()) == size;
}

// ---- thumbnails (MOD_CATALOG 6.1) -----------------------------------------------------------------

// A DDS of 256 x 256, DXT1 or DXT5, one level or the full chain, of exactly the size those give.
bool valid_thumbnail(std::string_view bytes)
{
    if (bytes.size() < 128 || bytes.size() > ThumbnailLimit || !bytes.starts_with("DDS "))
        return false;
    const auto u32_at = [&bytes](size_t offset) {
        u32 value = 0;
        std::memcpy(&value, bytes.data() + offset, 4);
        return value;
    };
    const u32 headerSize = u32_at(4), height = u32_at(12), width = u32_at(16), mips = u32_at(28);
    const u32 formatSize = u32_at(76), formatFlags = u32_at(80);
    const std::string_view fourcc = bytes.substr(84, 4);
    if (headerSize != 124 || width != 256 || height != 256 || formatSize != 32 || !(formatFlags & 0x4))
        return false;
    const u32 block = fourcc == "DXT1" ? 8 : fourcc == "DXT5" ? 16 : 0;
    const u32 levels = mips ? mips : 1;
    if (!block || (levels != 1 && levels != 9))
        return false;
    size_t expected = 128;
    for (u32 level = 0, side = 256; level != levels; ++level, side = std::max<u32>(side / 2, 1))
        expected += size_t(std::max<u32>((side + 3) / 4, 1)) * std::max<u32>((side + 3) / 4, 1) * block;
    return bytes.size() == expected;
}

// ---- proofs of work ------------------------------------------------------------------------------

u32 leading_zero_bits(const Net::Digest& digest)
{
    u32 bits = 0;
    for (int i = 0; i != 32; ++i)
    {
        if (!digest[i])
        {
            bits += 8;
            continue;
        }
        for (u8 mask = 0x80; mask && !(digest[i] & mask); mask >>= 1)
            ++bits;
        break;
    }
    return bits;
}

// The smallest-effort nonce search there is: every thread walks a residue class of its own, the first
// hit stops them all. False when stopped from outside.
bool proof_of_work(std::string_view prefix, u32 bits, u64& nonce, const std::stop_token& stop)
{
    // hashed once: every attempt adds its nonce to a copy
    Net::Sha256 base;
    base.Append(prefix.data(), prefix.size());
    constexpr size_t classes = 16;
    std::atomic_bool found{};
    std::atomic<u64> result{};
    const auto walk = [&](const size_t first) {
        char digits[24];
        Net::Digest digest;
        for (u64 candidate = first; !found.load(std::memory_order_relaxed) && !stop.stop_requested(); candidate += classes)
        {
            const auto end = std::to_chars(std::begin(digits), std::end(digits), candidate).ptr;
            Net::Sha256 attempt = base;
            attempt.Append(digits, static_cast<size_t>(end - digits));
            if (!attempt.Finish(digest))
                return;
            if (leading_zero_bits(digest) >= bits && !found.exchange(true))
                result.store(candidate);
        }
    };
    constexpr pcstr name = "proof of work";
    TaskScheduler->Wait(TaskScheduler->AddJob(
        JobPriority::Normal, name, [&walk] { TaskScheduler->ForEachIndex(name, classes, walk); }));
    nonce = result.load();
    return found.load();
}

// ---- the service ---------------------------------------------------------------------------------------

struct ReviewsSlot
{
    std::shared_ptr<const ModCatalog::Reviews> reviews;
};

// The worker's connections. A mirror has a client of its own: several are asked at once, each by one thread.
struct Lines
{
    Net::Client services = GameClient(ModTimeouts);
    std::unordered_map<std::string, Net::Client> mirrors;
};

struct Job
{
    std::function<void(Lines&)> run;
    // told why a job was given up: whoever waits for its answer stops waiting
    std::function<void(pcstr)> failed;
};

struct CatalogService
{
    ~CatalogService() { Stop(); }

    void Stop()
    {
        {
            std::lock_guard lock(mutex);
            stop.request_stop();
        }
        wake.notify_all();
        worker = {};
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    Threading::OwnThread worker;
    std::stop_source stop;
    // jobs queued or running: the deferred console commands wait for none
    std::atomic<u32> pending{};

    std::shared_ptr<const Snapshot> snapshot = std::make_shared<Snapshot>();
    bool refreshing{};
    bool loadedCache{};
    xr_string activeMirror;
    // the raw catalog files the snapshot was built from
    xr_string cards, vt, ratings;
    // VirusTotal answers asked with the player's key, per module id
    std::unordered_map<std::string, ModCatalog::VirusTotal> liveVt;
    xr_vector<xr_string> vtBusy;
    // when the last four VirusTotal requests went out; worker thread only
    std::deque<std::chrono::steady_clock::time_point> vtSent;
    // thumbnails: sha256 -> downloaded file, waiting for the UI thread; sha256 -> texture name
    xr_vector<std::pair<xr_string, std::filesystem::path>> toMount;
    std::unordered_map<std::string, xr_string> mounted;
    xr_vector<xr_string> thumbnailsWanted;
    xr_vector<xr_string> thumbnailsLost; // asked for in vain, until the catalog is loaded again
    std::unordered_map<std::string, xr_string> installedThumbnails;
    std::unordered_map<std::string, ReviewsSlot> reviews;
    ModCatalog::PostStatus post;
    // console commands waiting for a finished load (main thread only)
    xr_vector<ModCatalog::Deferred> deferred;
};

CatalogService& service()
{
    static CatalogService instance;
    return instance;
}

void worker_loop()
{
    CatalogService& s = service();
    Lines lines;
    while (true)
    {
        Job job;
        {
            std::unique_lock lock(s.mutex);
            s.wake.wait(lock, [&s] { return s.stop.stop_requested() || !s.jobs.empty(); });
            if (s.stop.stop_requested())
                return;
            job = std::move(s.jobs.front());
            s.jobs.pop_front();
        }
        // A file that cannot be reached and a failed allocation end the one job, not the process.
        try
        {
            job.run(lines);
        }
        catch (const std::exception& reason)
        {
            Msg("! [catalog] a job was given up: %s", reason.what());
            job.failed(reason.what());
        }
        s.pending.fetch_sub(1, std::memory_order_acq_rel);
    }
}

void enqueue(std::function<void(Lines&)> run, std::function<void(pcstr)> failed)
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    if (s.stop.stop_requested())
        return;
    s.pending.fetch_add(1, std::memory_order_acq_rel);
    s.jobs.push_back({std::move(run), std::move(failed)});
    if (!s.worker.joinable())
        s.worker = Threading::OwnThread("Mod Browser", &worker_loop);
    s.wake.notify_one();
}

// GitHub's API gives one address sixty answers an hour, and everybody behind a VPN has one address.
bool rationed(std::string_view mirror) { return mirror.starts_with("https://api.github.com/"); }

// In the order they are asked: the one that served last, the others, the rationed one.
xr_vector<xr_string> mirrors()
{
    xr_vector<xr_string> out = XMS::Catalog::BuiltInMirrors();
    if (!XMS::Catalog::QaMode())
        if (const auto index = XMS::Catalog::Current())
            for (const xr_string& mirror : index->mirrors)
                if (std::ranges::find(out, mirror) == out.end())
                    out.push_back(mirror);
    std::stable_sort(out.begin(), out.end(),
        [](const xr_string& a, const xr_string& b) { return !rationed(a) && rationed(b); });
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    if (const auto active = std::ranges::find(out, s.activeMirror); active != out.end())
        std::rotate(out.begin(), active, active + 1);
    return out;
}

// What a mirror said of a file of the catalog.
struct Told
{
    bool found{}; // else the mirror has no such file
    std::string body;
    // why it is not taken
    Trouble trouble{Trouble::None};
    xr_string why;
    bool late{}; // another one was faster
};

// One file of the catalog from the first mirror whose word `good` takes. `good` is called on that mirror's thread, and writes
// down what is wrong. None: `trouble` and `error` say why.
std::optional<Told> ask_mirrors(
    Lines& lines, const xr_string& name, size_t limit, const std::function<bool(Told&)>& good, Trouble& trouble, xr_string& error)
{
    CatalogService& s = service();
    const xr_vector<xr_string> bases = mirrors();
    xr_vector<Net::Client*> clients;
    for (const xr_string& base : bases)
    {
        auto line = lines.mirrors.find(std::string(base));
        if (line == lines.mirrors.end())
            line = lines.mirrors.emplace(std::string(base), GameClient(MirrorTimeouts)).first;
        clients.push_back(&line->second);
    }
    xr_vector<Told> told(bases.size());

    const auto ask = [&](size_t i, const std::function<void()>& heard, const std::stop_token& stop)
    {
        Told& word = told[i];
        Net::Request request{.url = std::string(bases[i]).append(name)};
        if (rationed(bases[i]))
            request.headers.push_back({"Accept", "application/vnd.github.raw+json"});
        Net::Answer answer;
        const Net::Failure failure = Net::Exchange(*clients[i], std::move(request), limit, answer, stop, heard);
        if (failure != Net::Failure::None)
        {
            word.late = failure == Net::Failure::Cancelled;
            word.trouble = failure == Net::Failure::Certificate ? Trouble::Secure :
                failure == Net::Failure::TooLarge               ? Trouble::Server :
                                                                  Trouble::Connection;
            word.why = Net::Describe(word.late ? Net::Failure::Silence : failure);
            return false;
        }
        if (answer.status != 200 && answer.status != 404)
        {
            word.trouble = Trouble::Server;
            word.why = xr_string(std::format("HTTP {}", answer.status));
            return false;
        }
        word.found = answer.status == 200;
        if (word.found)
            word.body = std::move(answer.body);
        return good(word);
    };
    const std::optional<size_t> first = Mirrors::First(bases.size(), ask, s.stop.get_token());

    trouble = bases.empty() ? Trouble::Server : Trouble::None;
    error = bases.empty() ? "no mirror is configured" : "";
    for (size_t i = 0; i != told.size(); ++i)
    {
        const Told& word = told[i];
        if (first == i || word.why.empty() || (first && word.late) || s.stop.stop_requested())
            continue;
        Msg("~ [catalog] %s%s: %s", bases[i].c_str(), name.c_str(), word.why.c_str());
        if (word.trouble > trouble)
        {
            trouble = word.trouble;
            error = bases[i] + name + ": " + word.why;
        }
    }
    if (!first)
    {
        if (s.stop.stop_requested())
            error = Net::Describe(Net::Failure::Cancelled);
        return {};
    }
    std::lock_guard lock(s.mutex);
    s.activeMirror = bases[*first];
    return std::move(told[*first]);
}

// A file a mirror does not have is simply empty.
bool any_word(Told&) { return true; }

// ---- building the snapshot -------------------------------------------------------------------------

Verdict judge(const XMS::Catalog::VtPolicy& policy, u32 trustedMalicious, u32 trustedSuspicious, u32 othersMalicious)
{
    if (trustedMalicious >= policy.blockTrusted || othersMalicious >= policy.blockOthers)
        return Verdict::Block;
    if (trustedSuspicious >= policy.warnTrusted || othersMalicious >= policy.warnOthers)
        return Verdict::Warn;
    return Verdict::Clean;
}

// How decisive a package's verdict is: block, warn, not scanned or no result, clean.
int vt_rank(Verdict verdict)
{
    switch (verdict)
    {
    case Verdict::Block: return 3;
    case Verdict::Warn: return 2;
    case Verdict::Unknown: return 1;
    case Verdict::Clean: return 0;
    }
    return 1;
}

// A release from the results of its packages (sha256, result), as ModCatalog::VirusTotal describes.
ModCatalog::VirusTotal vt_combine(const xr_vector<std::pair<xr_string, ModCatalog::VirusTotal>>& packages)
{
    ModCatalog::VirusTotal out;
    int decisive = -1;
    xr_string oldest;
    bool unknown = false;
    for (const auto& [sha, result] : packages)
    {
        if (vt_rank(result.verdict) > decisive)
        {
            decisive = vt_rank(result.verdict);
            out = result;
            out.package = sha;
        }
        unknown = unknown || result.unknown;
        if (!result.date.empty() && (oldest.empty() || result.date < oldest))
            oldest = result.date;
    }
    out.date = oldest;
    out.unknown = unknown;
    return out;
}

std::shared_ptr<Snapshot> build_snapshot(Status status, Trouble trouble, xr_string error)
{
    CatalogService& s = service();
    auto out = std::make_shared<Snapshot>();
    out->status = status;
    out->trouble = trouble;
    out->error = std::move(error);
    const std::shared_ptr<const XMS::Catalog::Index> index = XMS::Catalog::Current();
    if (!index)
        return out;
    out->serial = index->serial;
    out->reviewsWritable = !index->reviews.inboxUrl.empty() && !index->reviews.inboxField.empty() &&
        (index->reviews.inboxUrl.starts_with("https://") || (XMS::Catalog::QaMode() && Net::LoopbackAddress(index->reviews.inboxUrl)));

    xr_string cards, vt, ratings;
    {
        std::lock_guard lock(s.mutex);
        cards = s.cards;
        vt = s.vt;
        ratings = s.ratings;
    }

    for (const XMS::Catalog::Listing& listing : index->mods)
    {
        Entry& entry = out->entries.emplace_back();
        entry.id = listing.id;
        entry.github = listing.github;
        entry.listed = listing.date;
        entry.minVersion = listing.minVersion;
        entry.official = std::ranges::find(index->official, listing.id) != index->official.end();
        if (const XMS::Catalog::Revocation* revoked = index->Revoked(listing.id, "", listing.key.id))
            entry.revoked = revoked->reason.empty() ? xr_string("-") : revoked->reason;
    }

    // cards: each one on its author's signature alone
    std::string_view rest(cards);
    if (next_line(rest) == "xms-cards 1")
    {
        while (!rest.empty())
        {
            std::string_view header = next_line(rest);
            if (header.empty())
                continue;
            u64 length = 0;
            if (next_field(header) != "card")
                break;
            const std::string_view id = next_field(header);
            if (!Net::ReadNumber(next_field(header), length) || length > rest.size())
                break;
            const std::string_view bytes = rest.substr(0, static_cast<size_t>(length));
            rest.remove_prefix(static_cast<size_t>(length));
            const XMS::Catalog::Listing* listing = index->Find(id);
            const auto entry = std::ranges::find(out->entries, xr_string(id), &Entry::id);
            if (!listing || entry == out->entries.end())
                continue;
            ModRelease::Descriptor descriptor;
            xr_string why;
            if (!ModRelease::ParseDescriptor(bytes, descriptor, why) || descriptor.id != id ||
                !XMS::Catalog::VerifySigned(bytes, listing->key, why) ||
                ModRelease::ParseVersion(descriptor.version) < ModRelease::ParseVersion(listing->minVersion))
            {
                Msg("! [catalog] the card of [%s] is not used: %s", xr_string(id).c_str(), why.empty() ? "below the listed version" : why.c_str());
                continue;
            }
            if (const XMS::Catalog::Revocation* revoked = index->Revoked(id, descriptor.version, listing->key.id))
                entry->revoked = revoked->reason.empty() ? xr_string("-") : revoked->reason;
            entry->release = std::move(descriptor);
            entry->hasCard = true;
        }
    }

    // VirusTotal: the catalog's word, then the player's own
    std::unordered_map<std::string, ModCatalog::VirusTotal> byPackage;
    rest = vt;
    if (next_line(rest) == "xms-vt 1")
    {
        while (!rest.empty())
        {
            std::string_view line = next_line(rest);
            const std::string_view sha = next_field(line);
            ModCatalog::VirusTotal result;
            result.date = next_field(line);
            u64 engines = 0, tm = 0, ts = 0, om = 0;
            if (!is_hex64(sha) || !Net::ReadNumber(next_field(line), engines) || !Net::ReadNumber(next_field(line), tm) ||
                !Net::ReadNumber(next_field(line), ts) || !Net::ReadNumber(next_field(line), om))
                continue;
            result.engines = u32(engines);
            result.trustedMalicious = u32(tm);
            result.trustedSuspicious = u32(ts);
            result.othersMalicious = u32(om);
            const std::string_view names = trim(line);
            result.flaggedBy = names == "-" ? xr_string() : plain_text(names, false);
            result.verdict = judge(index->vt, result.trustedMalicious, result.trustedSuspicious, result.othersMalicious);
            byPackage[std::string(sha)] = std::move(result);
        }
    }

    std::unordered_map<std::string, ModCatalog::Rating> byModule;
    rest = ratings;
    if (next_line(rest) == "xms-ratings 1")
    {
        while (!rest.empty())
        {
            std::string_view line = next_line(rest);
            const std::string_view id = next_field(line);
            ModCatalog::Rating rating;
            u64 values[7]{};
            bool ok = !id.empty();
            for (u64& value : values)
                ok = ok && Net::ReadNumber(next_field(line), value);
            if (!ok)
                continue;
            rating.count = u32(values[0]);
            rating.average100 = u32(std::min<u64>(values[1], 500));
            for (int i = 0; i != 5; ++i)
                rating.stars[i] = u32(values[2 + i]);
            byModule[std::string(id)] = rating;
        }
    }

    std::lock_guard lock(s.mutex);
    for (Entry& entry : out->entries)
    {
        if (const auto rating = byModule.find(entry.id.c_str()); rating != byModule.end())
            entry.rating = rating->second;
        // every package of the release: a clean first part says nothing about the second
        if (entry.hasCard && !entry.release.packages.empty())
        {
            xr_vector<std::pair<xr_string, ModCatalog::VirusTotal>> packages;
            for (const ModRelease::Asset& package : entry.release.packages)
            {
                const auto result = byPackage.find(package.sha256.c_str());
                packages.emplace_back(package.sha256,
                    result != byPackage.end() ? result->second : ModCatalog::VirusTotal{});
            }
            entry.vt = vt_combine(packages);
        }
        if (const auto live = s.liveVt.find(entry.id.c_str()); live != s.liveVt.end())
            entry.vt = live->second;
        if (entry.hasCard && entry.release.card.thumbnail.present)
            if (const auto texture = s.mounted.find(entry.release.card.thumbnail.sha256.c_str()); texture != s.mounted.end())
                entry.thumbnailTexture = texture->second;
    }
    return out;
}

void publish(std::shared_ptr<Snapshot> next)
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    next->generation = s.snapshot->generation + 1;
    s.snapshot = std::move(next);
}

// the snapshot again with what changed around it (a thumbnail, a VirusTotal answer)
void republish()
{
    const std::shared_ptr<const Snapshot> current = ModCatalog::Current();
    publish(build_snapshot(current->status, current->trouble, current->error));
}

// What is known stays, and is said to be in another state. The service's mutex is the caller's.
void say_locked(CatalogService& s, Status status, Trouble trouble, xr_string error)
{
    auto next = std::make_shared<Snapshot>(*s.snapshot);
    next->status = status;
    next->trouble = trouble;
    next->error = std::move(error);
    ++next->generation;
    s.snapshot = std::move(next);
}

void load_cache()
{
    CatalogService& s = service();
    xr_string cards, vt, ratings;
    read_file(cache_path("cards.txt"), CardsLimit, cards);
    read_file(cache_path("vt.txt"), SmallFileLimit, vt);
    read_file(cache_path("ratings.txt"), SmallFileLimit, ratings);
    std::lock_guard lock(s.mutex);
    s.cards = std::move(cards);
    s.vt = std::move(vt);
    s.ratings = std::move(ratings);
    s.loadedCache = true;
}

// Whether a mirror gave an index this game may take.
bool good_index(Told& word)
{
    XMS::Catalog::Index index;
    word.trouble = Trouble::Server;
    if (!word.found)
        word.why = "not found";
    else if (!XMS::Catalog::ReadIndex(word.body, index, word.why))
    {
        if (word.why == "format")
        {
            word.trouble = Trouble::Outdated;
            word.why = "the game needs an update to read this catalog";
        }
    }
    // an older publication on a stale mirror: another mirror may have the current one
    else if (const u64 accepted = XMS::Catalog::AcceptedSerial(); index.serial < accepted)
        word.why = xr_string(std::format("serial {} is older than the accepted {}", index.serial, accepted));
    else
        return true;
    return false;
}

void run_refresh(Lines& lines, bool quiet)
{
    CatalogService& s = service();
    bool cached = false;
    {
        std::lock_guard lock(s.mutex);
        cached = s.loadedCache;
    }
    if (!cached)
        load_cache();
    if (!cached || !quiet)
        publish(build_snapshot(Status::Loading, Trouble::None, {}));

    Trouble trouble{};
    xr_string error;
    XMS::Catalog::Index index;
    const std::optional<Told> word =
        ask_mirrors(lines, "index.ltx", XMS::Catalog::MaximumIndexBytes, good_index, trouble, error);
    if (word)
        error.clear();
    if (!word || !XMS::Catalog::ReadIndex(word->body, index, error) || !XMS::Catalog::Accept(word->body, index, error))
    {
        const bool haveIndex = XMS::Catalog::Current() != nullptr;
        Msg("! [catalog] the catalog could not be loaded - %s%s", error.c_str(), haveIndex ? " (the cached catalog is shown)" : "");
        {
            std::lock_guard lock(s.mutex);
            s.refreshing = false;
        }
        publish(build_snapshot(haveIndex ? Status::Offline : Status::Failed, word ? Trouble::Unexpected : trouble, error));
        return;
    }
    xr_string mirror;
    {
        std::lock_guard lock(s.mutex);
        mirror = s.activeMirror;
    }

    // the rest from the same place first
    const auto fetch_optional = [&lines](const xr_string& name, size_t limit, xr_string& out) {
        Trouble kind{};
        xr_string why;
        const std::optional<Told> file = ask_mirrors(lines, name, limit, any_word, kind, why);
        if (!file)
        {
            Msg("~ [catalog] %s: the cached copy is kept", name.c_str());
            return;
        }
        out = file->body;
        (void)Platform::replace_file(cache_path(name), Platform::bytes_of(out), false);
    };
    xr_string cards, vt, ratings;
    {
        std::lock_guard lock(s.mutex);
        cards = s.cards;
        vt = s.vt;
        ratings = s.ratings;
    }
    fetch_optional("cards.txt", CardsLimit, cards);
    fetch_optional("vt.txt", SmallFileLimit, vt);
    fetch_optional("ratings.txt", SmallFileLimit, ratings);
    {
        std::lock_guard lock(s.mutex);
        s.cards = std::move(cards);
        s.vt = std::move(vt);
        s.ratings = std::move(ratings);
        s.refreshing = false;
        for (const xr_string& sha : std::exchange(s.thumbnailsLost, {}))
            std::erase(s.thumbnailsWanted, sha);
    }
    const auto snapshot = build_snapshot(Status::Ready, Trouble::None, {});
    Msg("* [catalog] serial %llu from %s: %zu module(s)", static_cast<unsigned long long>(snapshot->serial), mirror.c_str(),
        snapshot->entries.size());
    publish(snapshot);
    // a module installed by hand may turn out to be one of the catalog's releases (MOD_CATALOG 14.1)
    ModUpdateService::CatalogRefreshed();
}

// ---- thumbnails ------------------------------------------------------------------------------------------

void run_thumbnail(Lines& lines, const xr_string& sha, u64 size)
{
    CatalogService& s = service();
    const std::filesystem::path file = cache_path("thumbs") / (xr_string(sha) + ".dds").c_str();
    xr_string bytes;
    const auto sound = [&](std::string_view picture)
    {
        return picture.size() == size && Net::HashText(picture.data(), picture.size()) == std::string_view(sha) &&
            valid_thumbnail(picture);
    };
    bool ready = read_file(file, ThumbnailLimit, bytes) && sound(bytes);
    if (!ready)
    {
        Trouble trouble{};
        xr_string error;
        const std::optional<Told> word = ask_mirrors(lines, "thumbs/" + sha + ".dds", ThumbnailLimit, [&sound](Told& told)
        {
            if (told.found && sound(told.body))
                return true;
            told.trouble = Trouble::Server;
            told.why = told.found ? "not the picture the card names" : "not found";
            return false;
        }, trouble, error);
        ready = word && !Platform::replace_file(file, Platform::bytes_of(word->body), false);
    }
    std::lock_guard lock(s.mutex);
    if (ready)
        s.toMount.emplace_back(sha, file);
    else
        s.thumbnailsLost.push_back(sha);
}

// ---- reviews --------------------------------------------------------------------------------------------------

void run_reviews(Lines& lines, const xr_string& id)
{
    auto reviews = std::make_shared<ModCatalog::Reviews>();
    reviews->id = id;
    Trouble trouble{};
    xr_string error;
    const std::optional<Told> word =
        ask_mirrors(lines, "reviews/" + id + ".txt", SmallFileLimit, any_word, trouble, error);
    if (!word)
    {
        reviews->status = Status::Failed;
        reviews->error = error;
    }
    else
    {
        reviews->status = Status::Ready;
        std::string_view rest(word->body);
        if (next_line(rest) == "xms-reviews 1")
        {
            while (!rest.empty())
            {
                std::string_view header = next_line(rest);
                if (header.empty())
                    continue;
                if (next_field(header) != "review")
                    break;
                ModCatalog::Review review;
                review.keyId = next_field(header);
                u64 stars = 0, nameLength = 0, textLength = 0;
                if (!Net::ReadNumber(next_field(header), stars))
                    break;
                review.date = next_field(header);
                review.version = next_field(header);
                if (!Net::ReadNumber(next_field(header), nameLength) || !Net::ReadNumber(next_field(header), textLength) ||
                    nameLength + textLength > rest.size())
                    break;
                review.name = plain_text(rest.substr(0, static_cast<size_t>(nameLength)), false);
                review.text = plain_text(rest.substr(static_cast<size_t>(nameLength), static_cast<size_t>(textLength)), true);
                rest.remove_prefix(static_cast<size_t>(nameLength + textLength));
                if (!rest.empty() && rest.front() == '\n')
                    rest.remove_prefix(1);
                review.stars = u32(std::clamp<u64>(stars, 1, 5));
                reviews->list.push_back(std::move(review));
            }
        }
    }
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    s.reviews[id.c_str()].reviews = std::move(reviews);
}

// ---- VirusTotal ----------------------------------------------------------------------------------------------

constexpr pcstr VtCredential = "DeadAirRefined:VirusTotal";

xr_string vt_key()
{
    if (XMS::Catalog::QaMode())
        return Platform::variable("DAR_QA_VT_KEY").c_str();
    return xr_string(KeyStore::Read(VtCredential));
}

xr_string vt_base()
{
    if (XMS::Catalog::QaMode())
    {
        const std::string base = Platform::variable("DAR_QA_VT_BASE");
        return Net::LoopbackAddress(base) ? xr_string(base) : xr_string();
    }
    return "https://www.virustotal.com/";
}

// The free API takes 4 requests a minute: the first four go at once, every later one waits until
// the one four before it is a little over a minute old. Worker thread only; false when stopping.
bool vt_pace()
{
    CatalogService& s = service();
    if (s.vtSent.size() >= 4)
    {
        const auto due = s.vtSent.front() + std::chrono::seconds(61);
        if (const auto now = std::chrono::steady_clock::now(); now < due)
            Msg("~ [catalog] VirusTotal takes 4 requests a minute: the next one in %lld s",
                static_cast<long long>(std::chrono::ceil<std::chrono::seconds>(due - now).count()));
        while (std::chrono::steady_clock::now() < due)
        {
            if (s.stop.stop_requested())
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        s.vtSent.pop_front();
    }
    s.vtSent.push_back(std::chrono::steady_clock::now());
    return true;
}

// The report of one package. A package VirusTotal has never seen is an answer too (unknown); false
// when there is none to go by - a refused key, the quota, the network, an answer that is no report.
bool vt_ask(Net::Client& client, const xr_string& key, const xr_string& base, const xr_string& id,
    const xr_string& sha, const XMS::Catalog::VtPolicy& policy, ModCatalog::VirusTotal& result)
{
    Net::Answer answer;
    const Net::Failure failure = Net::Exchange(client, {.url = std::string(base + "api/v3/files/" + sha),
        .headers = {{"x-apikey", std::string(key)}, {"Accept", "application/json"}}}, SmallFileLimit, answer, service().stop.get_token());
    const bool asked = failure == Net::Failure::None;
    const unsigned status = answer.status;
    if (asked && status == 404)
    {
        result.unknown = true;
        return true;
    }
    if (!asked || status != 200)
    {
        Msg("! [catalog] VirusTotal did not answer for [%s]: %s", id.c_str(),
            !asked                               ? Net::Describe(failure) :
                (status == 401 || status == 403) ? "the key was refused" :
                status == 429                    ? "too many requests, try again in a minute" :
                                                   ("HTTP " + xr_string(std::to_string(status).c_str())).c_str());
        return false;
    }
    const std::optional<Net::Json> root = Net::Json::Parse(answer.body);
    const Net::Json* const data = root ? root->Find("data") : nullptr;
    const Net::Json* const attributes = data ? data->Find("attributes") : nullptr;
    const Net::Json* const results = attributes ? attributes->Find("last_analysis_results") : nullptr;
    if (!results || !results->Is(Net::Json::Type::Object))
    {
        Msg("! [catalog] VirusTotal's answer for [%s] is not a report", id.c_str());
        return false;
    }
    xr_vector<xr_string> flagged;
    for (const auto& [engine, verdict] : results->Members())
    {
        const std::string_view value = verdict.Text("category");
        if (value != "malicious" && value != "suspicious" && value != "undetected" && value != "harmless")
            continue;
        ++result.engines;
        const bool trusted = std::ranges::find(policy.trusted, xr_lowered(engine)) != policy.trusted.end();
        if (value == "malicious")
        {
            (trusted ? result.trustedMalicious : result.othersMalicious)++;
            flagged.push_back(plain_text(engine, false));
        }
        else if (value == "suspicious" && trusted)
        {
            ++result.trustedSuspicious;
            flagged.push_back(plain_text(engine, false));
        }
    }
    for (const xr_string& name : flagged)
        result.flaggedBy += (result.flaggedBy.empty() ? "" : ", ") + name;
    if (const std::optional<u64> date = attributes->Unsigned("last_analysis_date"))
        result.date = date_of_unix(*date);
    result.verdict = judge(policy, result.trustedMalicious, result.trustedSuspicious, result.othersMalicious);
    return true;
}

void run_vt(Net::Client& client, const xr_string& id)
{
    CatalogService& s = service();
    const auto finish = [&s, &id](const ModCatalog::VirusTotal* result) {
        {
            std::lock_guard lock(s.mutex);
            if (result)
                s.liveVt[id.c_str()] = *result;
            s.vtBusy.erase(std::remove(s.vtBusy.begin(), s.vtBusy.end(), id), s.vtBusy.end());
        }
        republish();
    };

    const std::shared_ptr<const Snapshot> snapshot = ModCatalog::Current();
    const Entry* entry = snapshot->Find(id);
    const std::shared_ptr<const XMS::Catalog::Index> index = XMS::Catalog::Current();
    const xr_string key = vt_key();
    const xr_string base = vt_base();
    if (!entry || !entry->hasCard || entry->release.packages.empty() || !index || key.empty() || base.empty())
    {
        finish(nullptr);
        return;
    }
    // every package, not the first alone: a release split in parts is as good as its worst part.
    // Copied - the snapshot may be replaced while a request waits for its turn.
    const xr_vector<ModRelease::Asset> packages = entry->release.packages;
    xr_vector<std::pair<xr_string, ModCatalog::VirusTotal>> results;
    for (size_t n = 0; n != packages.size(); ++n)
    {
        ModCatalog::VirusTotal result;
        if (!vt_pace() || !vt_ask(client, key, base, id, packages[n].sha256, index->vt, result))
        {
            finish(nullptr);
            return;
        }
        if (packages.size() > 1)
            Msg("* [catalog] VirusTotal for [%s] package %zu of %zu: %u engine(s), %u trusted malicious, "
                "%u trusted suspicious, %u other malicious%s",
                id.c_str(), n + 1, packages.size(), result.engines, result.trustedMalicious, result.trustedSuspicious,
                result.othersMalicious, result.unknown ? " (never scanned)" : "");
        results.emplace_back(packages[n].sha256, std::move(result));
    }
    ModCatalog::VirusTotal result = vt_combine(results);
    result.live = true;
    if (packages.size() == 1)
        Msg("* [catalog] VirusTotal for [%s]: %u engine(s), %u trusted malicious, %u trusted suspicious, "
            "%u other malicious%s",
            id.c_str(), result.engines, result.trustedMalicious, result.trustedSuspicious, result.othersMalicious,
            result.unknown ? " (never scanned)" : "");
    else
    {
        static constexpr pcstr verdicts[] = {"not scanned", "clean", "warn", "block"};
        const auto decisive = std::ranges::find(packages, result.package, &ModRelease::Asset::sha256);
        Msg("* [catalog] VirusTotal for [%s]: %s, decided by package %zu of %zu%s", id.c_str(),
            verdicts[static_cast<int>(result.verdict)], static_cast<size_t>(decisive - packages.begin()) + 1,
            packages.size(), result.unknown ? "; VirusTotal has never seen one of them" : "");
    }
    finish(&result);
}

// ---- reviews: identity, hardware, proofs, the post ------------------------------------------------------------------

// The numbers of the computer's board and of its installed system, salted by the catalog: one computer,
// one value, and neither number recoverable from it (MOD_CATALOG 12.1).
xr_string hardware_hash(const xr_string& salt)
{
    const Platform::Machine machine = Platform::this_machine();
    xr_string message = "xms-hw|" + salt;
    message.append("|").append(machine.board).append("|").append(machine.system);
    return Net::HashText(message.data(), message.size()).c_str();
}

class Identity
{
public:
    bool Open(xr_string& error)
    {
        switch (m_key.Open(XMS::Catalog::QaMode() ? "DeadAirRefined Review Identity QA" : "DeadAirRefined Review Identity"))
        {
        case KeyStore::SigningKey::Opened::NoStore: error = "the key storage of the system is not available"; return false;
        case KeyStore::SigningKey::Opened::NoKey: error = "the review identity could not be created"; return false;
        case KeyStore::SigningKey::Opened::Yes: break;
        }
        u8 point[64];
        if (!m_key.Public(point))
        {
            error = "the review identity cannot be read";
            return false;
        }
        m_public = "p256:";
        m_public += Net::EncodeBase64Url(point);
        XMS::Catalog::PublicKey parsed;
        XMS::Catalog::ParsePublicKey(m_public, parsed);
        m_id = parsed.id;
        return true;
    }

    bool Sign(std::string_view message, u8 (&signature)[64]) const
    {
        Net::Digest digest;
        return Net::Hash(message.data(), message.size(), digest) && m_key.Sign(digest, signature);
    }

    const xr_string& Public() const { return m_public; }
    const xr_string& Id() const { return m_id; }

private:
    KeyStore::SigningKey m_key;
    xr_string m_public;
    xr_string m_id;
};

void set_post(PostState state, PostFailure failure = PostFailure::None)
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    s.post.state = state;
    s.post.failure = failure;
}

void fail_post(const xr_string& id, PostFailure failure, pcstr reason)
{
    Msg("! [catalog] the review of [%s] was not sent: %s", id.c_str(), reason);
    set_post(PostState::Failed, failure);
}

// The identity's proof of work is paid once: the nonce is kept next to the catalog, where no
// script can reach it.
bool identity_proof(const Identity& identity, u32 bits, xr_string& nonce)
{
    const std::filesystem::path file = cache_path("identity.ltx");
    xr_string stored;
    if (read_file(file, 4096, stored))
    {
        std::string_view rest(stored);
        while (!rest.empty())
        {
            std::string_view line = next_line(rest);
            const size_t eq = line.find('=');
            if (eq != std::string_view::npos && trim(line.substr(0, eq)) == identity.Id())
            {
                nonce = trim(line.substr(eq + 1));
                const xr_string message = "xms-identity|" + identity.Public() + "|" + nonce;
                Net::Digest digest;
                if (Net::Hash(message.data(), message.size(), digest) && leading_zero_bits(digest) >= bits)
                    return true;
            }
        }
    }
    set_post(PostState::Identity);
    u64 value = 0;
    if (!proof_of_work("xms-identity|" + identity.Public() + "|", bits, value, service().stop.get_token()))
        return false;
    nonce = std::to_string(value).c_str();
    const xr_string text = "; the review identity's proof of work (MOD_CATALOG 12.1)\n" + identity.Id() + " = " + nonce + "\n";
    (void)Platform::replace_file(file, Platform::bytes_of(text), true);
    return true;
}

struct ReviewDraft
{
    xr_string id;
    xr_string version;
    u32 stars{};
    xr_string text;
    xr_string name;
};

void run_post(Net::Client& client, const ReviewDraft& draft)
{
    const std::shared_ptr<const XMS::Catalog::Index> index = XMS::Catalog::Current();
    if (!index || index->reviews.inboxUrl.empty() || index->reviews.inboxField.empty())
    {
        fail_post(draft.id, PostFailure::Closed, "reviews cannot be written in this catalog");
        return;
    }
    Identity identity;
    xr_string error, identityNonce;
    if (!identity.Open(error))
    {
        fail_post(draft.id, PostFailure::Identity, error.c_str());
        return;
    }
    if (!identity_proof(identity, index->reviews.identityBits, identityNonce))
    {
        fail_post(draft.id, PostFailure::Unexpected, "no proof of work");
        return;
    }
    set_post(PostState::Working);

    const std::string text = Net::EncodeBase64Url({reinterpret_cast<const u8*>(draft.text.data()), draft.text.size()});
    xr_string body = "xms-review 1\n";
    body += "mod = " + draft.id + "\n";
    body += "version = " + draft.version + "\n";
    body += "stars = " + xr_string(std::to_string(draft.stars).c_str()) + "\n";
    body += "date = " + now_utc() + "\n";
    body += "name = " + draft.name + "\n";
    body += "text = ";
    body += text;
    body += "\n";
    body += "hardware = " + hardware_hash(index->reviews.salt) + "\n";
    body += "identity = " + identity.Public() + "\n";
    body += "identity_pow = " + identityNonce + "\n";
    u64 nonce = 0;
    if (!proof_of_work("xms-review|" + body, index->reviews.reviewBits, nonce, service().stop.get_token()))
    {
        fail_post(draft.id, PostFailure::Unexpected, "no proof of work");
        return;
    }
    body += "pow = " + xr_string(std::to_string(nonce).c_str()) + "\n";
    u8 signature[64];
    if (!identity.Sign(body, signature))
    {
        fail_post(draft.id, PostFailure::Identity, "the review could not be signed");
        return;
    }
    body += "[signature]\nkey = " + identity.Public() + "\nsig = " + identity.Id() + ":";
    body += Net::EncodeBase64Url(signature);
    body += "\n";

    set_post(PostState::Sending);
    Net::Answer answer;
    const Net::Failure failure = Net::Exchange(client, {.url = std::string(index->reviews.inboxUrl), .method = "POST",
        .headers = {{"Content-Type", "application/x-www-form-urlencoded"}},
        .body = std::string(index->reviews.inboxField) + "=" + Net::EncodeForm(body)}, 1024 * 1024, answer, service().stop.get_token());
    if (failure != Net::Failure::None || answer.status < 200 || answer.status >= 400)
    {
        if (failure != Net::Failure::None)
            fail_post(draft.id, PostFailure::Network, Net::Describe(failure));
        else
            fail_post(draft.id, PostFailure::Server, ("HTTP " + std::to_string(answer.status)).c_str());
        return;
    }
    Msg("* [catalog] review of [%s] %s sent (%u star(s), identity %s)", draft.id.c_str(), draft.version.c_str(), draft.stars,
        identity.Id().c_str());
    set_post(PostState::Sent);
}
} // namespace

// ---- public -------------------------------------------------------------------------------------------------------

const ModCatalog::Entry* ModCatalog::Snapshot::Find(std::string_view id) const
{
    const auto found = std::ranges::find(entries, xr_string(id), &Entry::id);
    return found == entries.end() ? nullptr : &*found;
}

void ModCatalog::Refresh(const bool quiet)
{
    CatalogService& s = service();
    {
        std::lock_guard lock(s.mutex);
        if (!quiet)
            say_locked(s, Status::Loading, Trouble::None, {});
        if (s.refreshing)
            return;
        s.refreshing = true;
    }
    enqueue([quiet](Lines& lines) { run_refresh(lines, quiet); }, [](pcstr reason)
    {
        CatalogService& s = service();
        std::lock_guard lock(s.mutex);
        say_locked(s, s.snapshot->entries.empty() ? Status::Failed : Status::Offline, Trouble::Unexpected, reason);
        s.refreshing = false;
    });
}

std::shared_ptr<const Snapshot> ModCatalog::Current()
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    return s.snapshot;
}

void ModCatalog::WantThumbnail(pcstr id)
{
    const std::shared_ptr<const Snapshot> snapshot = Current();
    const Entry* entry = snapshot->Find(id);
    if (!entry || !entry->hasCard || !entry->release.card.thumbnail.present || !entry->thumbnailTexture.empty())
        return;
    const xr_string sha = entry->release.card.thumbnail.sha256;
    const u64 size = entry->release.card.thumbnail.size;
    CatalogService& s = service();
    {
        std::lock_guard lock(s.mutex);
        if (std::ranges::find(s.thumbnailsWanted, sha) != s.thumbnailsWanted.end())
            return;
        s.thumbnailsWanted.push_back(sha);
    }
    // (a thumbnail that did not come is a card without a picture)
    enqueue([sha, size](Lines& lines) { run_thumbnail(lines, sha, size); }, [](pcstr) {});
}

void ModCatalog::MountThumbnails()
{
    CatalogService& s = service();
    xr_vector<std::pair<xr_string, std::filesystem::path>> ready;
    {
        std::lock_guard lock(s.mutex);
        ready.swap(s.toMount);
    }
    if (ready.empty())
        return;
    for (const auto& [sha, file] : ready)
    {
        const xr_string relative = "textures\\xms_thumbs\\" + sha + ".dds";
        if (!XMS::MountFile(relative.c_str(), file.string().c_str()))
            continue;
        std::lock_guard lock(s.mutex);
        s.mounted[sha.c_str()] = "xms_thumbs\\" + sha;
    }
    republish();
}

xr_string ModCatalog::InstalledThumbnail(const XMS::Module& module)
{
    if (module.thumbnail.empty())
        return {};
    CatalogService& s = service();
    {
        std::lock_guard lock(s.mutex);
        if (const auto known = s.installedThumbnails.find(module.id.c_str()); known != s.installedThumbnails.end())
            return known->second;
    }
    const xr_string physical = module.root + module.thumbnail;
    xr_string bytes, texture;
    if (read_file(DiskPath(physical.c_str()), ThumbnailLimit, bytes) && valid_thumbnail(bytes))
    {
        // named by content, as the catalog's are: a module id has dots, and the texture loader
        // takes what follows the last one for an extension
        const xr_string sha(Net::HashText(bytes.data(), bytes.size()).c_str());
        const xr_string relative = "textures\\xms_thumbs\\" + sha + ".dds";
        if (XMS::MountFile(relative.c_str(), physical.c_str()))
            texture = "xms_thumbs\\" + sha;
    }
    else
        Msg("~ [catalog] module [%s]: %s is not a thumbnail (256 x 256 DXT1/DXT5 DDS)", module.id.c_str(), module.thumbnail.c_str());
    std::lock_guard lock(s.mutex);
    s.installedThumbnails[module.id.c_str()] = texture;
    return texture;
}

void ModCatalog::WantReviews(pcstr id)
{
    CatalogService& s = service();
    const xr_string key(id);
    {
        std::lock_guard lock(s.mutex);
        const auto found = s.reviews.find(key.c_str());
        if (found != s.reviews.end() && found->second.reviews && found->second.reviews->status == Status::Loading)
            return;
        auto loading = std::make_shared<Reviews>();
        loading->id = key;
        loading->status = Status::Loading;
        if (found != s.reviews.end() && found->second.reviews)
            loading->list = found->second.reviews->list;
        s.reviews[key.c_str()].reviews = std::move(loading);
    }
    enqueue([key](Lines& lines) { run_reviews(lines, key); }, [key](pcstr reason)
    {
        CatalogService& s = service();
        std::lock_guard lock(s.mutex);
        auto failed = std::make_shared<Reviews>(*s.reviews[key.c_str()].reviews);
        failed->status = Status::Failed;
        failed->error = reason;
        s.reviews[key.c_str()].reviews = std::move(failed);
    });
}

std::shared_ptr<const ModCatalog::Reviews> ModCatalog::GetReviews(pcstr id)
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    const auto found = s.reviews.find(id);
    return found == s.reviews.end() ? nullptr : found->second.reviews;
}

bool ModCatalog::HasVirusTotalKey() { return !vt_key().empty(); }

ModCatalog::KeyKept ModCatalog::SetVirusTotalKey(pcstr key)
{
    const xr_string value = xr_lowered(trim(key ? key : ""));
    if (!is_hex64(value))
        return KeyKept::Malformed;
    if (XMS::Catalog::QaMode())
    {
        Msg("! [catalog] the VirusTotal key was not stored: a QA run takes its key from DAR_QA_VT_KEY");
        return KeyKept::NotStored;
    }
    if (!KeyStore::Keep(VtCredential, value))
    {
        Msg("! [catalog] the VirusTotal key was not stored: the system's key storage did not take it");
        return KeyKept::NotStored;
    }
    return KeyKept::Yes;
}

void ModCatalog::CheckVirusTotal(pcstr id)
{
    CatalogService& s = service();
    const xr_string key(id);
    {
        std::lock_guard lock(s.mutex);
        if (std::ranges::find(s.vtBusy, key) != s.vtBusy.end())
            return;
        s.vtBusy.push_back(key);
    }
    enqueue([key](Lines& lines) { run_vt(lines.services, key); }, [key](pcstr)
    {
        CatalogService& s = service();
        std::lock_guard lock(s.mutex);
        std::erase(s.vtBusy, key);
    });
}

bool ModCatalog::VirusTotalBusy(pcstr id)
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    return std::ranges::find(s.vtBusy, xr_string(id)) != s.vtBusy.end();
}

size_t ModCatalog::TextLength(std::string_view utf8)
{
    utf8 = trim(utf8);
    return static_cast<size_t>(std::ranges::count_if(utf8, [](char c) { return (static_cast<u8>(c) & 0xC0) != 0x80; }));
}

pcstr ModCatalog::Advice(Trouble trouble)
{
    switch (trouble)
    {
    case Trouble::None: break;
    case Trouble::Server: return "st_mods_catalog_fail_server";
    case Trouble::Connection: return "st_mods_catalog_fail_network";
    case Trouble::Secure: return "st_mods_catalog_fail_secure";
    case Trouble::Outdated: return "st_mods_catalog_fail_outdated";
    case Trouble::Unexpected: return "st_mods_catalog_fail_unexpected";
    }
    return "";
}

pcstr ModCatalog::Advice(PostFailure failure)
{
    switch (failure)
    {
    case PostFailure::None: break;
    case PostFailure::Closed: return "st_mods_review_fail_closed";
    case PostFailure::Draft: return "st_mods_review_fail_draft";
    case PostFailure::Busy: return "st_mods_review_fail_busy";
    case PostFailure::Identity: return "st_mods_review_fail_identity";
    case PostFailure::Network: return "st_mods_review_fail_network";
    case PostFailure::Server: return "st_mods_review_fail_server";
    case PostFailure::Unexpected: return "st_mods_review_fail_unexpected";
    }
    return "";
}

ModCatalog::PostFailure ModCatalog::PostReview(pcstr id, u32 stars, const xr_string& text, const xr_string& name)
{
    const std::shared_ptr<const Snapshot> snapshot = Current();
    const XMS::Module* module = XMS::FindModule(id);
    const xr_string body(trim(text));
    const size_t length = TextLength(body);
    const auto refuse = [id](PostFailure failure, pcstr reason)
    {
        Msg("! [catalog] review of [%s] not sent: %s", id, reason);
        return failure;
    };
    if (!snapshot->reviewsWritable)
        return refuse(PostFailure::Closed, "reviews cannot be written in this catalog");
    // the catalog's module, not another author's under the same id
    if (!module || !XMS::Catalog::IsCatalogModule(*module) || !snapshot->Find(id))
        return refuse(PostFailure::Closed, "only an installed module of the catalog can be reviewed");
    if (stars < 1 || stars > 5)
        return refuse(PostFailure::Draft, "pick from one to five stars");
    if (length < ReviewMinimum || length > ReviewMaximum)
        return refuse(PostFailure::Draft, "a review is 30 to 2000 characters long");

    CatalogService& s = service();
    {
        std::lock_guard lock(s.mutex);
        if (s.post.state == PostState::Identity || s.post.state == PostState::Working || s.post.state == PostState::Sending)
            return refuse(PostFailure::Busy, "a review is being sent");
        s.post = {};
        s.post.state = PostState::Working;
        s.post.id = id;
    }
    ReviewDraft draft;
    draft.id = id;
    draft.version = module->version;
    draft.stars = stars;
    draft.text = plain_text(body, true);
    xr_string shortName;
    for (size_t i = 0, count = 0; i < name.size() && count < ReviewNameMaximum; ++count)
    {
        size_t step = 1;
        const u8 c = static_cast<u8>(name[i]);
        if (c >= 0xF0)
            step = 4;
        else if (c >= 0xE0)
            step = 3;
        else if (c >= 0xC0)
            step = 2;
        shortName += name.substr(i, step);
        i += step;
    }
    draft.name = xr_string(trim(plain_text(shortName, false)));
    enqueue([draft](Lines& lines) { run_post(lines.services, draft); },
        [reviewed = draft.id](pcstr reason) { fail_post(reviewed, PostFailure::Unexpected, reason); });
    return PostFailure::None;
}

ModCatalog::PostStatus ModCatalog::GetPostStatus()
{
    CatalogService& s = service();
    std::lock_guard lock(s.mutex);
    return s.post;
}

bool ModCatalog::OpenVirusTotalReport(pcstr id)
{
    const std::shared_ptr<const Snapshot> snapshot = Current();
    const Entry* entry = snapshot->Find(id);
    if (!entry || !entry->hasCard || entry->release.packages.empty())
        return false;
    // the report of the package the verdict comes from: one part of a split release can be flagged alone
    const xr_string& sha = is_hex64(entry->vt.package) ? entry->vt.package : entry->release.packages.front().sha256;
    if (!is_hex64(sha))
        return false;
    // built from the hash alone: nothing a card says reaches the command line
    return Platform::open_address("https://www.virustotal.com/gui/file/" + sha);
}

std::optional<ModCatalog::Deferred> ModCatalog::Tick()
{
    MountThumbnails();
    CatalogService& s = service();
    if (s.deferred.empty())
        return {};
    const Status status = Current()->status;
    bool loading = false;
    {
        std::lock_guard lock(s.mutex);
        loading = s.refreshing;
    }
    if (loading || status == Status::Idle || status == Status::Loading || s.pending.load(std::memory_order_acquire))
        return {};
    // one per frame: a command that queues work (a VirusTotal lookup) is done before the next runs
    Deferred next = std::move(s.deferred.front());
    s.deferred.erase(s.deferred.begin());
    return next;
}

void ModCatalog::RunWhenLoaded(const xr_string& command)
{
    service().deferred.push_back({command, XMS::Protect::CurrentOrigin()});
}

void ModCatalog::Shutdown() { service().Stop(); }
