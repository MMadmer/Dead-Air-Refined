// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "ModUpdateService.h"

#include "ContentService.h"
#include "GameClient.h"
#include "ModCatalog.h"
#include "ModRelease.h"
#include "RemoteConfig.h"

#include "xrContentSync/ModuleUpdate.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/System.h"
#include "xrCore/ProductVersion.h"
#include "xrCore/Threading/OwnThread.h"
#include "xrCore/Tuning.h"
#include "xrXms/xms_catalog.h"
#include "xrXms/xms_core.h"
#include "xrNet/Hash.h"
#include "xrNet/Text.h"

// the player's word: releases made for a newer game are taken all the same (`mods_any_game_version`)
int g_mods_any_game_version = 0;

bool ModUpdateService::AnyGameVersion() { return g_mods_any_game_version != 0; }

void ModUpdateService::SetAnyGameVersion(bool on)
{
    if ((g_mods_any_game_version != 0) == on)
        return;
    g_mods_any_game_version = on ? 1 : 0;
    Msg("* [mods] releases made for other game versions: %s", on ? "taken" : "refused");
    // what was blocked or available is judged again
    RecheckGameVersions();
}

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using ModUpdateService::Failure;
using ModUpdateService::ModuleStatus;
using ModUpdateService::State;

constexpr std::string_view ModReleaseHost = "https://github.com";
// configs\engine\module_updates.ltx
struct ModuleUpdates
{
    u32 fetched_kept;

    void Read(const Tuning::Section& in) { in(fetched_kept, "fetched_kept", 1, 36500); }
};
const Tuning::Table<ModuleUpdates> g_module_updates{"engine_module_updates"};
// a module whose files were never held against a catalog in this process
constexpr u64 ModNotHeld = ~0ull;

// what the check learned about a release, kept for the update that usually follows
struct ModKnownIndex
{
    xr_string sha256;
    std::shared_ptr<const ModRelease::FileIndex> index;
};

// What holding an installed module against a release found: whether a release of its own version
// is the same, and what another one is expected to download. Either reads much of the module, so
// the answer is kept for as long as it holds: the same release (the hash of its index) over the
// same installation (the manifest's size and time).
struct ModVerdict
{
    xr_string id;
    xr_string index;
    xr_string stamp;
    bool same{};
    u64 bytes{}; // !same: what the update is expected to download
};

// A file of a module installed by hand, hashed while its size and write time stay put.
struct ModLocalFile
{
    xr_string id;
    xr_string path; // relative to the module folder, '/' separators, UTF-8
    u64 size{};
    u64 time{}; // of the last write, in the ticks of the system's file clock
    xr_string sha256;
};

// Why a module installed by hand was not taken for a catalog installation, while its files and the
// catalog stay what they were: the probe is not repeated for nothing.
struct ModAdoptVerdict
{
    xr_string id;
    xr_string digest; // mod_content_digest of the files
    xr_string basis;  // "<catalog serial>:<index SHA-256 of the latest release>"
    bool modified{};  // the files are no release; otherwise a release the catalog does not take
    xr_string reason;
};

// An update on offer whose download is still to be worked out.
struct ModOffer
{
    size_t module{};
    ModRelease::Descriptor descriptor;
};

struct ModService
{
    ~ModService()
    {
        stop.request_stop();
        task.request_stop();
    }

    std::mutex mutex;
    xr_vector<ModuleStatus> modules;
    std::deque<size_t> queue;
    // Mod Browser installations: their statuses, the ones waiting, the one in flight
    xr_vector<ModuleStatus> installs;
    std::deque<xr_string> installQueue;
    xr_string activeInstall;
    std::optional<size_t> activeUpdate;
    // console requests waiting for the check to say what is available
    xr_vector<xr_string> requestedIds;
    bool requestedAll{};
    bool checkRequested{};
    // the official list's revision the official marks were last worked out for (MOD_UPDATES 4.1)
    std::optional<u32> officialRevision;
    bool workerRunning{};
    u32 stagedThisRun{};

    // worker thread only: one worker runs at a time, so these need no lock
    xr_vector<ModKnownIndex> indexes;
    xr_vector<ModVerdict> verdicts;
    bool verdictsLoaded{};
    std::deque<ModOffer> offers;
    // modules installed by hand (MOD_CATALOG 14.1): hashes, verdicts, adoptions - modules\.catalog\local.txt
    xr_vector<ModLocalFile> localFiles;
    xr_vector<ModAdoptVerdict> adoptVerdicts;
    xr_vector<xr_string> adoptions; // the file's "a" lines, verbatim
    bool localLoaded{};

    // per module, under the mutex: the catalog serial its files were last held against
    xr_vector<u64> adoptSerials;

    bool initialized{};
    std::stop_source stop; // of everything
    std::stop_source task; // of what the worker does now, new for each task
    std::atomic_bool restartPrompt{};
    std::atomic<u64> progressDone{};
    std::atomic<u64> progressTotal{};
    Threading::OwnThread worker;
};

ModService& mod_service()
{
    static ModService instance;
    return instance;
}

// The status slot of the installation in flight: an installed module has a row of XMS::Modules(),
// a module being installed has none yet.
constexpr size_t ModInstallSlot = static_cast<size_t>(-1);

// Why a module its author withdrew from the catalog is neither installed nor updated through it.
constexpr pcstr ModWithdrawnByAuthor = "its author withdrew it from the Mod Browser";

template <typename Change>
void mod_set_status(size_t index, const Change& change)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    if (index != ModInstallSlot)
    {
        change(service.modules[index]);
        return;
    }
    for (ModuleStatus& status : service.installs)
        if (status.id == service.activeInstall)
            change(status);
}

// What stopped a step: its kind for the player, the words for the log.
struct ModReason
{
    Failure failure{Failure::None};
    xr_string text;

    explicit operator bool() const { return failure != Failure::None; }
};

void mod_set_state(size_t index, State state, ModReason reason = {})
{
    mod_set_status(index, [&](ModuleStatus& status)
    {
        status.state = state;
        status.failure = reason.failure;
        status.message = std::move(reason.text);
    });
}

bool mod_stopped() { return mod_service().stop.stop_requested() || mod_service().task.stop_requested(); }
std::stop_token mod_stop_token() { return mod_service().task.get_token(); }

std::filesystem::path mod_utf8_path(std::string_view text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end())).make_preferred();
}

// QA only: a loopback stand-in for github.com.
std::string mod_qa_base()
{
    if (!Core.Params || !strstr(Core.Params, "-qa_update"))
        return {};
    std::string base = Platform::variable("DAR_QA_MOD_UPDATE_BASE");
    if (!Net::LoopbackAddress(base))
        return {};
    while (!base.empty() && base.back() == '/')
        base.pop_back();
    return base;
}

std::string mod_release_url(std::string_view repository, std::string_view path)
{
    std::string url = mod_qa_base();
    if (url.empty())
        url = ModReleaseHost;
    return url.append("/").append(repository).append("/releases/").append(path);
}

// The one URL shape of the contract: the asset of whatever release GitHub calls Latest.
std::string mod_asset_url(const xr_string& repository, const xr_string& asset)
{
    return mod_release_url(repository, "latest/download/").append(asset);
}

// An asset of the release tagged `tag`, where the "latest" address cannot reach an older release.
std::string mod_tagged_asset_url(const xr_string& repository, const xr_string& tag, const xr_string& asset)
{
    return mod_release_url(repository, "download/").append(tag).append("/").append(asset);
}

// a small text asset, whole, into memory
Net::Fetch mod_fetch_text(Net::Client& client, const std::string& url, size_t limit, std::string& body, ModReason& reason)
{
    constexpr unsigned Attempts = 3;
    std::string error;
    Net::Fetch fetched = Net::FetchText(client, {.url = url}, limit, body, error, mod_stop_token());
    for (unsigned failures = 1; fetched == Net::Fetch::Failed && failures != Attempts && client.Pause(failures, mod_stop_token()); ++failures)
        fetched = Net::FetchText(client, {.url = url}, limit, body, error, mod_stop_token());
    if (fetched == Net::Fetch::Refused || fetched == Net::Fetch::Failed)
        reason = {fetched == Net::Fetch::Refused ? Failure::Server : Failure::Network, xr_string(error)};
    return fetched;
}

Net::Fetch mod_fetch_descriptor(Net::Client& client, const XMS::Module& module, ModRelease::Descriptor& descriptor,
    ModReason& reason, std::string* text = nullptr)
{
    std::string body;
    const Net::Fetch fetched = mod_fetch_text(client, mod_asset_url(module.update_github, module.id + ".update.ltx"),
        ModRelease::MaximumDescriptorBytes, body, reason);
    if (fetched != Net::Fetch::Ok)
        return fetched;
    if (text)
        *text = body;
    if (!ModRelease::ParseDescriptor(body, descriptor, reason.text))
    {
        reason.failure = Failure::Damaged;
        return Net::Fetch::Refused;
    }
    if (descriptor.id != module.id)
    {
        reason = {Failure::Damaged, "descriptor belongs to another module"};
        return Net::Fetch::Refused;
    }
    return Net::Fetch::Ok;
}

// The index the descriptor names: the one the check already fetched when it is still the same
// file, a fresh download otherwise.
std::shared_ptr<const ModRelease::FileIndex> mod_fetch_index(Net::Client& client, size_t moduleIndex,
    const XMS::Module& module, const ModRelease::Descriptor& descriptor, ModReason& reason)
{
    ModKnownIndex scratch;
    ModKnownIndex& known = moduleIndex == ModInstallSlot ? scratch : mod_service().indexes[moduleIndex];
    if (known.index && known.sha256 == descriptor.index.sha256)
        return known.index;

    std::string body;
    if (mod_fetch_text(client, mod_asset_url(module.update_github, descriptor.index.name),
            static_cast<size_t>(descriptor.index.size), body, reason) != Net::Fetch::Ok)
    {
        if (!reason)
            reason = {Failure::Damaged, "release has no file index"};
        return nullptr;
    }
    if (body.size() != descriptor.index.size || Net::HashText(body.data(), body.size()) != std::string_view(descriptor.index.sha256))
    {
        reason = {Failure::Damaged, "file index does not match the descriptor"};
        return nullptr;
    }

    auto index = std::make_shared<ModRelease::FileIndex>();
    if (!ModRelease::ParseFileIndex(body, descriptor, *index, reason.text))
    {
        reason.failure = Failure::Damaged;
        return nullptr;
    }
    known.sha256 = descriptor.index.sha256;
    known.index = index;
    return index;
}

// modules\.fetched\<id>\<index>: the bytes of a release that is being downloaded. Beside the staging
// folder, which a failed update leaves empty.
std::filesystem::path mod_fetched_root()
{
    return DiskPath(XMS::StagedRoot().c_str()).parent_path().parent_path() / L".fetched";
}

std::filesystem::path mod_fetched_of(const XMS::Module& module, const ModRelease::Descriptor& descriptor)
{
    return mod_fetched_root() / module.id.c_str() / descriptor.index.sha256.substr(0, 16).c_str();
}

template <class Condition>
void mod_remove_entries(const std::filesystem::path& folder, const Condition& goes)
{
    std::vector<std::filesystem::path> entries;
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder, error), last; !error && entry != last; entry.increment(error))
        if (goes(entry->path()))
            entries.push_back(entry->path());
    for (const std::filesystem::path& entry : entries)
        std::filesystem::remove_all(entry, error);
}

// When something in a folder was written for the last time: what lies deeper does not move the
// time of the folder itself.
std::filesystem::file_time_type mod_last_written(const std::filesystem::path& folder)
{
    std::error_code error;
    auto newest = std::filesystem::last_write_time(folder, error);
    if (error)
        return std::filesystem::file_time_type::max();
    for (std::filesystem::recursive_directory_iterator entry(folder, error), last; !error && entry != last; entry.increment(error))
    {
        std::error_code unread;
        if (const auto written = entry->last_write_time(unread); !unread)
            newest = std::max(newest, written);
    }
    return newest;
}

// Downloads nobody came back for.
void mod_sweep_fetched()
{
    if (XMS::StagedRoot().empty())
        return;
    const auto oldest = std::filesystem::file_time_type::clock::now() - std::chrono::days(g_module_updates->fetched_kept);
    mod_remove_entries(mod_fetched_root(), [&](const std::filesystem::path& path)
    { return mod_last_written(path) < oldest; });
}

ModuleUpdate::Asset mod_update_asset(const xr_string& repository, const ModRelease::Asset& asset)
{
    if (asset.name.empty())
        return {};
    return {asset.name.c_str(), mod_asset_url(repository, asset.name), asset.size, asset.sha256.c_str()};
}

ModuleUpdate::Release mod_module_release(const XMS::Module& module, const ModRelease::Descriptor& descriptor,
    const ModRelease::FileIndex& index)
{
    ModuleUpdate::Release release;
    for (const ModRelease::Asset& package : descriptor.packages)
        release.packages.push_back(mod_update_asset(module.update_github, package));
    release.pack = mod_update_asset(module.update_github, descriptor.updatePack);
    release.elsewhere = [repository = module.update_github](const std::string& tag, const std::string& asset)
    { return mod_tagged_asset_url(repository, tag.c_str(), asset.c_str()); };
    for (const ModRelease::FileEntry& entry : index.files)
        release.files.push_back({entry.path.c_str(), entry.sha256.c_str(), entry.size, entry.package,
            {entry.offset, entry.offset + entry.packed}, entry.deflated});
    return release;
}

// ---- a release of the version that is already installed -----------------------------------
//
// An author who takes a release down and publishes the same version again means the players
// who have it to get the new files. Versions cannot tell the two releases apart; content can.

// <game>\modules\.update_state: "<id>\t<index sha256>\t<stamp>\t<same 0|1>\t<bytes>" per line
std::filesystem::path mod_verdict_file()
{
    return DiskPath(XMS::StagedRoot().c_str()).parent_path().parent_path() / L".update_state";
}

// splits a line into exactly `count` tab-separated fields, the last one taking the rest
bool mod_split_tabs(std::string_view line, size_t count, xr_vector<std::string_view>& out)
{
    out.clear();
    while (out.size() + 1 < count)
    {
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos)
            return false;
        out.push_back(line.substr(0, tab));
        line.remove_prefix(tab + 1);
    }
    out.push_back(line);
    return true;
}

// A line of a file this service wrote, without its end.
bool mod_next_line(std::ifstream& file, std::string& line)
{
    if (!std::getline(file, line))
        return false;
    if (line.ends_with('\r'))
        line.pop_back();
    return true;
}

void mod_write_file(const std::filesystem::path& path, const xr_string& text, pcstr what)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (const std::error_code failed = Platform::replace_file(path, Platform::bytes_of(text), false))
        Msg("! [mods] %s could not be kept: %s", what, failed.message().c_str());
}

void mod_load_verdicts(ModService& service)
{
    if (service.verdictsLoaded)
        return;
    service.verdictsLoaded = true;
    std::ifstream file(mod_verdict_file(), std::ios::binary);
    std::string line;
    xr_vector<std::string_view> fields;
    while (service.verdicts.size() < 4096 && mod_next_line(file, line))
    {
        u64 bytes = 0;
        if (mod_split_tabs(line, 5, fields) && !fields[0].empty() && Net::ReadNumber(fields[4], bytes))
            service.verdicts.push_back(
                {xr_string(fields[0]), xr_string(fields[1]), xr_string(fields[2]), fields[3] != "0", bytes});
    }
}

void mod_save_verdicts(const ModService& service)
{
    xr_string text;
    for (const ModVerdict& verdict : service.verdicts)
        text.append(verdict.id).append("\t").append(verdict.index).append("\t").append(verdict.stamp).append(verdict.same ? "\t1\t" : "\t0\t")
            .append(std::to_string(verdict.bytes)).append("\n");
    mod_write_file(mod_verdict_file(), text, "what is known of the installed modules");
}

// Staging leaves the installed module where it is until the next start, and whether that start
// swaps it in is not known here. The verdict is dropped rather than guessed; the first check
// after the swap compares once and writes the true one.
void mod_forget_verdict(ModService& service, const xr_string& id)
{
    mod_load_verdicts(service);
    if (std::erase_if(service.verdicts, [&](const ModVerdict& verdict) { return verdict.id == id; }))
        mod_save_verdicts(service);
}

xr_string mod_manifest_stamp(const XMS::Module& module)
{
    const std::filesystem::path manifest = DiskPath(module.root.c_str()) / L"mod.ltx";
    std::error_code error;
    const u64 size = std::filesystem::file_size(manifest, error);
    if (error)
        return {};
    const auto written = std::filesystem::last_write_time(manifest, error);
    if (error)
        return {};
    string64 text;
    xr_sprintf(text, "%llu:%lld", static_cast<unsigned long long>(size),
        static_cast<long long>(written.time_since_epoch().count()));
    return text;
}

// What is known of the release over the module as it is installed; null when that is still to be read.
const ModVerdict* mod_known_verdict(ModService& service, const XMS::Module& module, const xr_string& stamp,
    const ModRelease::Descriptor& descriptor)
{
    mod_load_verdicts(service);
    const auto known = std::ranges::find_if(service.verdicts, [&](const ModVerdict& verdict)
    { return verdict.id == module.id && verdict.stamp == stamp && verdict.index == descriptor.index.sha256; });
    return stamp.empty() || known == service.verdicts.end() ? nullptr : &*known;
}

void mod_keep_verdict(ModService& service, const XMS::Module& module, const xr_string& stamp,
    const ModRelease::Descriptor& descriptor, bool same, u64 bytes)
{
    if (stamp.empty())
        return;
    std::erase_if(service.verdicts, [&](const ModVerdict& verdict) { return verdict.id == module.id; });
    service.verdicts.push_back({module.id, descriptor.index.sha256, stamp, same, bytes});
    mod_save_verdicts(service);
}

enum class ModCompare
{
    Same,
    Differs,
    Cancelled
};

// Every file the release lists, where the release wants it: the size first - another size
// settles it without a read - then the content. Files the module holds beyond the release do not
// count; a stray desktop.ini is not an update. `bytes` is the packed size of the content that
// did not match, each content once, which is what staging would go and fetch.
ModCompare mod_compare_installed(const XMS::Module& module, const ModRelease::FileIndex& index, u64& bytes)
{
    ModService& service = mod_service();
    const std::filesystem::path root = DiskPath(module.root.c_str());
    std::unordered_set<std::string> wanted;
    std::vector<std::pair<const ModRelease::FileEntry*, std::filesystem::path>> sized;
    u64 total = 0;
    bytes = 0;
    for (const ModRelease::FileEntry& entry : index.files)
    {
        std::filesystem::path path = root / mod_utf8_path(entry.path);
        std::error_code error;
        const u64 size = std::filesystem::file_size(path, error);
        if (error || size != entry.size)
        {
            if (wanted.insert(entry.sha256.c_str()).second)
                bytes += entry.packed;
            continue;
        }
        total += size;
        sized.emplace_back(&entry, std::move(path));
    }

    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(total, std::memory_order_release);
    for (const auto& [entry, path] : sized)
    {
        const std::string digest = Net::HashFile(path, mod_stop_token());
        if (mod_stopped())
            return ModCompare::Cancelled;
        if (digest != entry->sha256.c_str() && wanted.insert(entry->sha256.c_str()).second)
            bytes += entry->packed;
        service.progressDone.fetch_add(entry->size, std::memory_order_acq_rel);
    }
    return wanted.empty() ? ModCompare::Same : ModCompare::Differs;
}

// True when the release is the installed version with other content. A comparison that could
// not be made answers false: nothing is offered without proof.
bool mod_reissued(Net::Client& client, size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& descriptor, u64& bytes)
{
    ModService& service = mod_service();
    const xr_string stamp = mod_manifest_stamp(module);
    if (const ModVerdict* known = mod_known_verdict(service, module, stamp, descriptor))
    {
        bytes = known->bytes;
        return !known->same;
    }

    ModReason reason;
    const auto files = mod_fetch_index(client, moduleIndex, module, descriptor, reason);
    if (!files)
    {
        Msg("* [mods] %s: the release of the installed version could not be compared - %s", module.id.c_str(),
            reason.text.c_str());
        return false;
    }
    mod_set_state(moduleIndex, State::Preparing);
    const ModCompare compared = mod_compare_installed(module, *files, bytes);
    if (compared == ModCompare::Cancelled)
        return false;

    if (compared == ModCompare::Same)
        Msg("* [mods] %s: the installed files are release %s", module.id.c_str(), descriptor.version.c_str());
    mod_keep_verdict(service, module, stamp, descriptor, compared == ModCompare::Same, bytes);
    return compared == ModCompare::Differs;
}

void mod_quote_download(size_t index, const XMS::Module& module, const ModRelease::Descriptor& descriptor, u64 bytes)
{
    mod_set_status(index, [bytes](ModuleStatus& status) { status.totalBytes = bytes; });
    Msg("* [mods] %s: about %llu of %llu byte(s) to download", module.id.c_str(), static_cast<unsigned long long>(bytes),
        static_cast<unsigned long long>(descriptor.PackageBytes()));
}

// An update on offer comes with its size: the one a check worked out before, or one that is worked
// out when the player waits for nothing. Until then the offer quotes the packages whole.
void mod_size_offer(size_t index, const XMS::Module& module, const ModRelease::Descriptor& descriptor)
{
    ModService& service = mod_service();
    std::erase_if(service.offers, [index](const ModOffer& offer) { return offer.module == index; });
    if (const ModVerdict* known = mod_known_verdict(service, module, mod_manifest_stamp(module), descriptor))
        mod_quote_download(index, module, descriptor, known->bytes);
    else
        service.offers.push_back({index, descriptor});
}

void mod_run_estimate(Net::Client& client, const ModOffer& offer)
{
    ModService& service = mod_service();
    {
        // refused by the catalog's rules or taken since
        std::lock_guard lock(service.mutex);
        if (service.modules[offer.module].state != State::Available)
            return;
    }
    const XMS::Module& module = XMS::Modules()[offer.module];
    const xr_string stamp = mod_manifest_stamp(module);
    ModReason reason;
    const auto files = mod_fetch_index(client, offer.module, module, offer.descriptor, reason);
    if (!files)
        return;
    ModuleUpdate work(mod_module_release(module, offer.descriptor, *files), DiskPath(module.root.c_str()), {},
        mod_fetched_of(module, offer.descriptor));
    const u64 bytes = work.Estimate(mod_stop_token());
    if (mod_stopped())
        return;
    mod_keep_verdict(service, module, stamp, offer.descriptor, false, bytes);
    mod_quote_download(offer.module, module, offer.descriptor, bytes);
}

// a release that asks for a newer game than this one
bool mod_needs_newer_game(const ModRelease::Descriptor& descriptor)
{
    return !descriptor.requiresGame.empty() &&
        ModRelease::ParseVersion(descriptor.requiresGame) > ModRelease::ParseVersion(DeadAirRefined::Version);
}

// a release this build cannot read, or one that asks for a newer game the player did not take
bool mod_release_blocked(const ModRelease::Descriptor& descriptor)
{
    return descriptor.schema > ModRelease::SupportedSchema ||
        (mod_needs_newer_game(descriptor) && !ModUpdateService::AnyGameVersion());
}

// Turns a descriptor into the state the Mods menu shows. True when the release can be taken.
// `reissue`: the release is the installed version with other content - see mod_reissued.
bool mod_evaluate(size_t index, const xr_string& installedVersion, const ModRelease::Descriptor& descriptor,
    u64 downloadBytes, bool reissue = false)
{
    const bool ahead = ModRelease::ParseVersion(descriptor.version) > ModRelease::ParseVersion(installedVersion);
    reissue = reissue && !ahead;
    const bool newer = ahead || reissue;
    const bool unreadable = descriptor.schema > ModRelease::SupportedSchema;
    const bool gameTooOld = !unreadable && mod_needs_newer_game(descriptor);
    // the player takes releases made for other game versions: said, not refused
    const bool refused = gameTooOld && !ModUpdateService::AnyGameVersion();

    mod_set_status(index, [&](ModuleStatus& status)
    {
        status.failure = Failure::None;
        status.message.clear();
        status.version = newer ? descriptor.version : xr_string();
        status.reissue = reissue;
        status.requiresGame = newer && gameTooOld ? descriptor.requiresGame : xr_string();
        status.totalBytes = newer && !unreadable ? downloadBytes : 0;
        status.downloadedBytes = 0;
        status.state = !newer ? State::Current : (unreadable || refused) ? State::Blocked : State::Available;
    });
    return newer && !unreadable && !refused;
}

// ---- the mod catalog (docs/dead-air/MOD_CATALOG.md) -----------------------------------------

// A module the catalog lists under its own repository, or one the Mod Browser installed.
bool mod_is_catalog(const XMS::Module& module) { return XMS::Catalog::IsCatalogModule(module); }

// The catalog's word on a release of a catalog module: listed under this repository, not revoked,
// not below the lowest listed version, signed by the author key the catalog names. Without a reason it is taken.
ModReason mod_catalog_refusal(const XMS::Module& module, std::string_view text, const ModRelease::Descriptor& descriptor)
{
    const std::shared_ptr<const XMS::Catalog::Index> index = XMS::Catalog::Current();
    const XMS::Catalog::Listing* listing = index ? index->Find(module.id) : nullptr;
    // the catalog checks no release of a withdrawn module, so none is taken
    if (!listing && XMS::Catalog::Withdrawn(module))
        return {Failure::Unlisted, ModWithdrawnByAuthor};
    if (!index)
        return {Failure::Network, "the mod catalog has not been loaded yet"};
    if (!listing)
        return {Failure::Unlisted, "the mod catalog no longer lists this module"};
    if (0 != xr_stricmp(listing->github.c_str(), module.update_github.c_str()))
        return {Failure::Moved, "the catalog names another repository for this module"};
    if (const XMS::Catalog::Revocation* revoked = index->Revoked(module.id, descriptor.version, listing->key.id))
        return {Failure::Rules, "withdrawn from the mod catalog: " + (revoked->reason.empty() ? xr_string("no reason given") : revoked->reason)};
    if (ModRelease::ParseVersion(descriptor.version) < ModRelease::ParseVersion(listing->minVersion))
        return {Failure::Rules, "below the lowest version the catalog lists (" + listing->minVersion + ")"};
    xr_string error;
    if (!XMS::Catalog::VerifySigned(text, listing->key, error))
        return {Failure::Rules, "not signed by the author's key the catalog names (" + error + ")"};
    return {};
}

// What the index of a catalog release may hold (MOD_CATALOG 8, paths) and that its card and its
// manifest are one text.
xr_string mod_catalog_index_refusal(const ModRelease::Descriptor& descriptor, const ModRelease::FileIndex& index)
{
    for (const ModRelease::FileEntry& entry : index.files)
    {
        xr_string why;
        if (!ModRelease::CatalogPathAllowed(entry.path, why))
            return entry.path + ": " + why;
        if (entry.path == "mod.ltx" && descriptor.card.manifest.present &&
            (descriptor.card.manifest.sha256 != entry.sha256 || descriptor.card.manifest.size != entry.size))
            return "the card does not describe this release's mod.ltx";
    }
    return {};
}

void mod_log_disclaimer()
{
    Msg("~ [mods] Modules are made by third parties. The author of Dead Air: Refined is not responsible for "
        "them: the safety measures of the mod catalog are taken, but there is no absolute guarantee.");
}

Failure mod_failure(ModuleUpdate::Result stopped)
{
    switch (stopped)
    {
    case ModuleUpdate::Result::Network: return Failure::Network;
    case ModuleUpdate::Result::Server: return Failure::Server;
    case ModuleUpdate::Result::Disk: return Failure::Disk;
    case ModuleUpdate::Result::Damaged: return Failure::Damaged;
    case ModuleUpdate::Result::Done:
    case ModuleUpdate::Result::Cancelled: break; // the game closes: nobody is told
    }
    return Failure::None;
}

// False with Failure::Rules when it is the catalog that does not take the release.
bool mod_stage(size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& descriptor, const ModRelease::FileIndex& index, ModReason& reason, bool catalog, bool install)
{
    ModService& service = mod_service();
    if (catalog)
    {
        if (xr_string refusal = mod_catalog_index_refusal(descriptor, index); !refusal.empty())
        {
            reason = {Failure::Rules, std::move(refusal)};
            return false;
        }
    }
    const std::filesystem::path staging = DiskPath(XMS::StagedRoot().c_str()) / module.id.c_str();
    const std::filesystem::path payload = staging / L"payload";

    XMS::DiscardStaged(module.id.c_str());
    std::error_code fileError;
    std::filesystem::create_directories(payload, fileError);
    if (fileError)
    {
        reason = {Failure::Disk, "could not create the staging folder"};
        return false;
    }

    // Of an update that was interrupted the bytes that arrived are still here, as long as the
    // release is the same.
    const std::filesystem::path cache = mod_fetched_of(module, descriptor);
    const std::filesystem::path fetched = cache.parent_path();
    mod_remove_entries(fetched, [&](const std::filesystem::path& path) { return path != cache; });

    ModuleUpdate work(mod_module_release(module, descriptor, index), DiskPath(module.root.c_str()), payload, cache);
    const UpdateFiles::Progress progress{service.progressDone, service.progressTotal};
    std::string error;
    if (const ModuleUpdate::Result made = work.Prepare(progress, mod_stop_token(), error); made != ModuleUpdate::Result::Done)
    {
        reason = {mod_failure(made), xr_string(error)};
        return false;
    }

    if (std::filesystem::space(staging, fileError).available < work.SpaceNeeded())
    {
        reason = {Failure::Space, "not enough free disk space"};
        return false;
    }

    Msg("* [mods] %s: %zu of %zu file(s) already here, downloading %llu byte(s)", module.id.c_str(), work.Reused(),
        index.files.size(), static_cast<unsigned long long>(work.DownloadBytes()));
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(work.DownloadBytes(), std::memory_order_release);
    mod_set_state(moduleIndex, State::Downloading);
    if (const ModuleUpdate::Result made = work.Build(progress, mod_stop_token(), error); made != ModuleUpdate::Result::Done)
    {
        reason = {mod_failure(made), xr_string(error)};
        return false;
    }

    xr_string id, version;
    if (!ModRelease::ReadManifestIdentity(payload / L"mod.ltx", id, version) || id != module.id ||
        ModRelease::ParseVersion(version) != ModRelease::ParseVersion(descriptor.version))
    {
        reason = {Failure::Damaged, "release does not hold the module and version its descriptor names"};
        return false;
    }
    // every byte is the author's now; what they are is the catalog's question (MOD_CATALOG 8)
    if (catalog)
    {
        for (const ModRelease::FileEntry& entry : index.files)
        {
            xr_string why;
            if (!ModRelease::CatalogFileAllowed(payload / mod_utf8_path(entry.path), why))
            {
                reason = {Failure::Rules, entry.path + ": " + why};
                return false;
            }
        }
    }
    if (!(install ? XMS::MarkStagedInstall(module.id.c_str(), descriptor.version.c_str(), reason.text) :
                    XMS::MarkStagedReady(module.id.c_str(), descriptor.version.c_str(), reason.text)))
    {
        reason.failure = Failure::Disk;
        return false;
    }
    std::filesystem::remove_all(fetched, fileError);
    return true;
}

void mod_run_update(Net::Client& client, size_t index)
{
    const XMS::Module& module = XMS::Modules()[index];
    ModService& service = mod_service();
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(0, std::memory_order_release);
    mod_set_state(index, State::Preparing);

    // Fetched again rather than kept from the check: the assets are addressed through
    // "latest", and a release published in between would answer with another version's files.
    ModRelease::Descriptor descriptor;
    ModReason reason;
    std::string text;
    const Net::Fetch fetched = mod_fetch_descriptor(client, module, descriptor, reason, &text);
    if (mod_stopped())
        return;
    if (fetched != Net::Fetch::Ok)
    {
        Msg("! [mods] %s: update failed - %s", module.id.c_str(), reason.text.c_str());
        mod_set_state(index, fetched == Net::Fetch::NotFound ? State::NoRelease : State::Failed, std::move(reason));
        return;
    }
    const bool catalog = mod_is_catalog(module);
    // the check has usually compared already, and then this is a lookup
    u64 reissueBytes = 0;
    const bool reissue = ModRelease::ParseVersion(descriptor.version) == ModRelease::ParseVersion(module.version) &&
        mod_reissued(client, index, module, descriptor, reissueBytes);
    if (mod_stopped() || !mod_evaluate(index, module.version, descriptor, descriptor.PackageBytes(), reissue))
        return;
    if (catalog)
    {
        if (ModReason refusal = mod_catalog_refusal(module, text, descriptor))
        {
            Msg("! [mods] %s: update %s refused - %s", module.id.c_str(), descriptor.version.c_str(), refusal.text.c_str());
            mod_set_state(index, State::Refused, std::move(refusal));
            return;
        }
    }

    mod_set_state(index, State::Preparing);
    const auto files = mod_fetch_index(client, index, module, descriptor, reason);
    if (files && mod_stage(index, module, descriptor, *files, reason, catalog, false))
    {
        Msg("* [mods] %s: %s staged, applied by the next start", module.id.c_str(), descriptor.version.c_str());
        mod_forget_verdict(service, module.id);
        mod_set_state(index, State::Staged);
        std::lock_guard lock(service.mutex);
        ++service.stagedThisRun;
        return;
    }

    XMS::DiscardStaged(module.id.c_str());
    if (mod_stopped())
        return;
    const bool refused = reason.failure == Failure::Rules;
    Msg("! [mods] %s: update %s - %s", module.id.c_str(), refused ? "refused" : "failed", reason.text.c_str());
    mod_set_state(index, refused ? State::Refused : State::Failed, std::move(reason));
}

// Why a module the catalog does not list is not installed; `catalog` is null while there is none.
ModReason mod_unlisted(const XMS::Catalog::Index* catalog, pcstr id)
{
    if (!catalog)
        return {Failure::Network, "the mod catalog has not been loaded yet"};
    return {Failure::Unlisted, catalog->FindWithdrawn(id) ? ModWithdrawnByAuthor : "the mod catalog does not list this module"};
}

// A module the catalog lists, installed from nothing: its live release, the catalog's rules,
// the same staging as an update with no installed files to reuse.
void mod_run_install(Net::Client& client, const xr_string& id)
{
    ModService& service = mod_service();
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(0, std::memory_order_release);
    mod_set_state(ModInstallSlot, State::Preparing);

    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    const XMS::Catalog::Listing* listing = catalog ? catalog->Find(id) : nullptr;
    ModReason reason;
    if (!listing || XMS::FindModule(id.c_str()))
    {
        if (listing)
            reason = {Failure::Present, "the module is installed already"};
        else
            reason = mod_unlisted(catalog.get(), id.c_str());
        Msg("! [mods] %s: installation failed - %s", id.c_str(), reason.text.c_str());
        mod_set_state(ModInstallSlot, State::Failed, std::move(reason));
        return;
    }
    XMS::Module module;
    module.id = id;
    module.update_github = listing->github;

    ModRelease::Descriptor descriptor;
    std::string text;
    const Net::Fetch fetched = mod_fetch_descriptor(client, module, descriptor, reason, &text);
    if (mod_stopped())
        return;
    if (fetched != Net::Fetch::Ok)
    {
        if (fetched == Net::Fetch::NotFound)
            reason = {Failure::Server, "the module's repository publishes no release"};
        Msg("! [mods] %s: installation failed - %s", id.c_str(), reason.text.c_str());
        mod_set_state(ModInstallSlot, State::Failed, std::move(reason));
        return;
    }
    const bool unreadable = descriptor.schema > ModRelease::SupportedSchema;
    if (mod_needs_newer_game(descriptor) && !unreadable && ModUpdateService::AnyGameVersion())
        Msg("~ [mods] %s %s asks for Dead Air: Refined %s and is installed all the same: the player takes other game versions",
            id.c_str(), descriptor.version.c_str(), descriptor.requiresGame.c_str());
    if (mod_release_blocked(descriptor))
    {
        mod_set_status(ModInstallSlot, [&](ModuleStatus& status)
        {
            status.state = State::Blocked;
            status.version = descriptor.version;
            status.requiresGame = unreadable ? xr_string() : descriptor.requiresGame;
        });
        return;
    }
    if (ModReason refusal = mod_catalog_refusal(module, text, descriptor))
    {
        Msg("! [mods] %s: installation of %s refused - %s", id.c_str(), descriptor.version.c_str(), refusal.text.c_str());
        mod_set_state(ModInstallSlot, State::Refused, std::move(refusal));
        return;
    }
    mod_set_status(ModInstallSlot, [&](ModuleStatus& status) { status.version = descriptor.version; });

    const auto files = mod_fetch_index(client, ModInstallSlot, module, descriptor, reason);
    if (files && mod_stage(ModInstallSlot, module, descriptor, *files, reason, true, true))
    {
        Msg("* [mods] %s: %s staged for installation by the next start", id.c_str(), descriptor.version.c_str());
        mod_set_state(ModInstallSlot, State::Staged);
        std::lock_guard lock(service.mutex);
        ++service.stagedThisRun;
        return;
    }
    XMS::DiscardStaged(id.c_str());
    if (mod_stopped())
        return;
    const bool refused = reason.failure == Failure::Rules;
    Msg("! [mods] %s: installation %s - %s", id.c_str(), refused ? "refused" : "failed", reason.text.c_str());
    mod_set_state(ModInstallSlot, refused ? State::Refused : State::Failed, std::move(reason));
}

// ---- modules installed by hand (docs/dead-air/MOD_CATALOG.md 14.1) --------------------------------
//
// A module copied into modules\ by hand that is a release of the catalog byte for byte is recorded
// the way the browser records its own installations; from then on it is one of them. Byte for byte
// means every file the game sees against the release's index - path, size, SHA-256 - and nothing
// besides; the index is the one the author's signed descriptor names. Anything else stays a module
// installed by hand and nothing of it is touched.

constexpr size_t ModLocalMaximumFiles = 200000;

// modules\.catalog\local.txt, tab-separated:
//   f <id> <size> <time> <sha256> <path>      a file's hash while its size and time hold
//   v <id> <digest> <basis> <d|r> <reason>    a probe that took nothing: the files differ, or refused
//   a <id> <version> <index sha256> <date>    an adoption, for whoever wonders where a record came from
std::filesystem::path mod_local_file()
{
    return DiskPath(XMS::Catalog::CacheRoot().c_str()) / L"local.txt";
}

void mod_load_local(ModService& service)
{
    if (service.localLoaded)
        return;
    service.localLoaded = true;
    std::ifstream file(mod_local_file(), std::ios::binary);
    std::string kept;
    xr_vector<std::string_view> fields;
    while (service.localFiles.size() < ModLocalMaximumFiles * 4 && mod_next_line(file, kept))
    {
        const std::string_view line = kept;
        if (line.starts_with("f\t") && mod_split_tabs(line.substr(2), 5, fields))
        {
            ModLocalFile entry;
            entry.id = fields[0];
            entry.path = fields[4];
            entry.sha256 = fields[3];
            if (Net::ReadNumber(fields[1], entry.size) && Net::ReadNumber(fields[2], entry.time) && entry.sha256.size() == 64)
                service.localFiles.push_back(std::move(entry));
        }
        else if (line.starts_with("v\t") && mod_split_tabs(line.substr(2), 5, fields))
            service.adoptVerdicts.push_back(
                {xr_string(fields[0]), xr_string(fields[1]), xr_string(fields[2]), fields[3] == "d", xr_string(fields[4])});
        else if (line.starts_with("a\t"))
            service.adoptions.emplace_back(line);
    }
}

void mod_save_local(const ModService& service)
{
    xr_string text = "xms-local 1\n";
    for (const xr_string& line : service.adoptions)
        text.append(line).append("\n");
    // what is kept of a module that is gone would only ever be read for another module of its id
    for (const ModAdoptVerdict& verdict : service.adoptVerdicts)
        if (XMS::FindModule(verdict.id.c_str()))
            text.append("v\t").append(verdict.id).append("\t").append(verdict.digest).append("\t").append(verdict.basis)
                .append(verdict.modified ? "\td\t" : "\tr\t").append(verdict.reason).append("\n");
    for (const ModLocalFile& entry : service.localFiles)
        if (XMS::FindModule(entry.id.c_str()))
            text.append("f\t").append(entry.id).append("\t").append(std::to_string(entry.size)).append("\t")
                .append(std::to_string(entry.time)).append("\t").append(entry.sha256).append("\t").append(entry.path).append("\n");
    mod_write_file(mod_local_file(), text, "the hashes of the modules' files");
}

// With '/' between the folders; empty for a name that is no text.
xr_string mod_utf8(const std::filesystem::path& path)
{
    try
    {
        const std::u8string text = path.generic_u8string();
        return xr_string(text.begin(), text.end());
    }
    catch (const std::system_error&)
    {
        return {};
    }
}

// What the game sees in a module folder, and the first entry that keeps it from being a release
// copy: a dot-name (.git), a hidden or system file, a link - what XMS walks past is still the
// player's, and a catalog update replaces the folder whole. Thumbs.db and desktop.ini are
// Explorer's own and count for nothing.
struct ModLocalSnapshot
{
    xr_vector<ModLocalFile> files;
    xr_string extra;
};

void mod_walk_local(const std::filesystem::path& root, const std::filesystem::path& relative, ModLocalSnapshot& out, u32 depth)
{
    std::error_code error;
    for (std::filesystem::directory_iterator entry(root / relative, error), last; !error && entry != last; entry.increment(error))
    {
        const std::filesystem::path name = entry->path().filename();
        const std::filesystem::path path = relative / name;
        std::error_code unread;
        const bool folder = entry->is_directory(unread);
        const xr_string text = mod_utf8(path);
        const pcstr leaf = text.c_str() + (text.rfind('/') + 1);
        if (!folder && (xr_stricmp(leaf, "Thumbs.db") == 0 || xr_stricmp(leaf, "desktop.ini") == 0))
            continue;
        const bool tooling = text.empty() || *leaf == '.' || Platform::set_apart(entry->path());
        if (tooling || depth > 64 || out.files.size() >= ModLocalMaximumFiles)
        {
            if (out.extra.empty())
                out.extra = text.empty() ? "a file whose name is no text" : text.c_str();
            continue;
        }
        if (folder)
        {
            mod_walk_local(root, path, out, depth + 1);
            continue;
        }
        ModLocalFile& file = out.files.emplace_back();
        file.path = text;
        file.size = entry->file_size(unread);
        file.time = static_cast<u64>(entry->last_write_time(unread).time_since_epoch().count());
    }
}

// The module's files with their hashes: from the cache where size and time still hold, hashed
// otherwise. False when cancelled.
bool mod_local_snapshot(size_t moduleIndex, const XMS::Module& module, ModLocalSnapshot& out)
{
    ModService& service = mod_service();
    mod_load_local(service);
    const std::filesystem::path root = DiskPath(module.root.c_str());
    mod_walk_local(root, {}, out, 0);

    std::unordered_map<std::string, const ModLocalFile*> cached;
    for (const ModLocalFile& entry : service.localFiles)
        if (entry.id == module.id)
            cached.emplace(entry.path.c_str(), &entry);
    u64 total = 0;
    for (ModLocalFile& file : out.files)
    {
        file.id = module.id;
        const auto known = cached.find(file.path.c_str());
        if (known != cached.end() && known->second->size == file.size && known->second->time == file.time)
            file.sha256 = known->second->sha256;
        else
            total += file.size;
    }

    if (total)
    {
        mod_set_state(moduleIndex, State::Preparing);
        service.progressDone.store(0, std::memory_order_release);
        service.progressTotal.store(total, std::memory_order_release);
    }
    for (ModLocalFile& file : out.files)
    {
        if (!file.sha256.empty())
            continue;
        file.sha256 = Net::HashFile(root / mod_utf8_path(file.path), mod_stop_token());
        if (mod_stopped())
            return false;
        // a file that cannot be read cannot be shown to be the release's
        if (file.sha256.empty() && out.extra.empty())
            out.extra = file.path;
        service.progressDone.fetch_add(file.size, std::memory_order_acq_rel);
    }

    const auto stale = std::ranges::remove_if(service.localFiles, [&](const ModLocalFile& entry) { return entry.id == module.id; });
    service.localFiles.erase(stale.begin(), stale.end());
    for (const ModLocalFile& file : out.files)
        if (!file.sha256.empty())
            service.localFiles.push_back(file);
    return true;
}

// SHA-256 over "<path>\t<size>\t<sha256>\n" of every file, the path in ASCII lower case, the lines
// in byte order: one text for a folder on the disk and for a release's index alike, so two equal
// digests are two equal sets of files.
xr_string mod_content_digest(xr_vector<xr_string> lines)
{
    std::ranges::sort(lines);
    xr_string text;
    for (const xr_string& line : lines)
        text += line;
    return Net::HashText(text.data(), text.size()).c_str();
}

xr_string mod_digest_line(std::string_view path, u64 size, std::string_view sha256)
{
    xr_string line(path);
    for (char& c : line)
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    line += "\t" + xr_string(std::to_string(size).c_str()) + "\t" + xr_string(sha256) + "\n";
    return line;
}

xr_string mod_local_digest(const ModLocalSnapshot& local)
{
    xr_vector<xr_string> lines;
    for (const ModLocalFile& file : local.files)
        lines.push_back(mod_digest_line(file.path, file.size, file.sha256));
    return mod_content_digest(std::move(lines));
}

xr_string mod_index_digest(const ModRelease::FileIndex& index)
{
    xr_vector<xr_string> lines;
    for (const ModRelease::FileEntry& entry : index.files)
        lines.push_back(mod_digest_line(entry.path, entry.size, entry.sha256));
    return mod_content_digest(std::move(lines));
}

// A release that may be the one on the disk: its descriptor, verbatim for the signature, and the
// tag it was reached under - empty for the latest release.
struct ModCandidate
{
    ModRelease::Descriptor descriptor;
    std::string text;
    xr_string tag;
};

// The release of one version. A version is tagged v<version>, or v<version>-r<N> when it
// went out again after a deletion, and never has two releases of one version out (MOD_UPDATES 2.5);
// the game reads no release list, so it asks for those names until one answers. False when the
// network failed - nothing is concluded from that.
bool mod_tagged_candidates(Net::Client& client, const XMS::Module& module, xr_vector<ModCandidate>& out)
{
    // the tag is spelt from the manifest: only what a tag and a URL both take
    if (module.version.empty() || module.version.size() > 32 ||
        module.version.find_first_not_of("0123456789.ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-") != xr_string::npos)
        return true;
    for (u32 attempt = 1; attempt <= 5 && !mod_stopped(); ++attempt)
    {
        xr_string tag = "v" + module.version;
        if (attempt > 1)
            tag += "-r" + xr_string(std::to_string(attempt).c_str());
        ModCandidate candidate;
        ModReason reason;
        switch (mod_fetch_text(client, mod_tagged_asset_url(module.update_github, tag, module.id + ".update.ltx"),
            ModRelease::MaximumDescriptorBytes, candidate.text, reason))
        {
        case Net::Fetch::NotFound: continue;
        case Net::Fetch::Refused:
        case Net::Fetch::Failed:
            Msg("~ [mods] %s: release %s could not be read - %s", module.id.c_str(), tag.c_str(), reason.text.c_str());
            return false;
        case Net::Fetch::Ok: break;
        }
        if (!ModRelease::ParseDescriptor(candidate.text, candidate.descriptor, reason.text) || candidate.descriptor.id != module.id ||
            ModRelease::ParseVersion(candidate.descriptor.version) != ModRelease::ParseVersion(module.version))
            continue;
        candidate.tag = std::move(tag);
        out.push_back(std::move(candidate));
        break;
    }
    return !mod_stopped();
}

// The index a candidate names, checked against the descriptor's size and SHA-256.
std::shared_ptr<const ModRelease::FileIndex> mod_candidate_index(Net::Client& client, size_t moduleIndex,
    const XMS::Module& module, const ModCandidate& candidate, ModReason& reason)
{
    if (candidate.tag.empty())
        return mod_fetch_index(client, moduleIndex, module, candidate.descriptor, reason);
    const ModRelease::Descriptor& descriptor = candidate.descriptor;
    std::string body;
    if (mod_fetch_text(client, mod_tagged_asset_url(module.update_github, candidate.tag, descriptor.index.name),
            static_cast<size_t>(descriptor.index.size), body, reason) != Net::Fetch::Ok)
    {
        if (!reason)
            reason = {Failure::Damaged, "release has no file index"};
        return nullptr;
    }
    if (body.size() != descriptor.index.size || Net::HashText(body.data(), body.size()) != std::string_view(descriptor.index.sha256))
    {
        reason = {Failure::Damaged, "file index does not match the descriptor"};
        return nullptr;
    }
    auto index = std::make_shared<ModRelease::FileIndex>();
    if (!ModRelease::ParseFileIndex(body, descriptor, *index, reason.text))
    {
        reason.failure = Failure::Damaged;
        return nullptr;
    }
    return index;
}

// Whether the module is one to hold against the catalog: installed by hand, listed - or withdrawn
// by its author - under the repository its own manifest names. The id alone never makes a
// module the catalog's: another author's module may carry it.
bool mod_adoption_candidate(const XMS::Module& module)
{
    return ModRelease::ValidModuleId(module.id) && !module.update_github.empty() &&
        !XMS::Catalog::InstalledFromBrowser(module.id.c_str()) &&
        (XMS::Catalog::Listed(module) || XMS::Catalog::Withdrawn(module)) && XMS::StagedAction(module.id.c_str()).empty();
}

enum class ModAdopt
{
    Adopted,
    Declined, // the files are no release of the catalog: modified, the author's build, another version
    Refused,  // they are a release, one the catalog does not stand behind (withdrawn, flagged, forbidden content)
    Unknown   // the network or a cancel left it open: asked again next time
};

// The catalog's word on a release that holds exactly the module's files. Empty = taken.
xr_string mod_adoption_refusal(const XMS::Catalog::Index& catalog, const XMS::Catalog::Listing& listing,
    const XMS::Module& module, const ModRelease::Descriptor& descriptor, const ModRelease::FileIndex& index)
{
    // a withdrawn version stays what it is on the disk: disabled at the start with the reason
    if (const XMS::Catalog::Revocation* revoked = catalog.Revoked(module.id, descriptor.version, listing.key.id))
        return "the catalog withdrew release " + descriptor.version + ": " +
            (revoked->reason.empty() ? xr_string("no reason given") : revoked->reason);
    if (const auto snapshot = ModCatalog::Current(); const ModCatalog::Entry* entry = snapshot->Find(module.id))
        if (entry->hasCard && entry->release.index.sha256 == descriptor.index.sha256 && entry->vt.verdict == ModCatalog::Verdict::Block)
            return "VirusTotal: flagged by " + (entry->vt.flaggedBy.empty() ? xr_string("antivirus engines") : entry->vt.flaggedBy);
    xr_string why = mod_catalog_index_refusal(descriptor, index);
    if (!why.empty())
        return why;
    const std::filesystem::path root = DiskPath(module.root.c_str());
    for (const ModRelease::FileEntry& entry : index.files)
        if (!ModRelease::CatalogFileAllowed(root / mod_utf8_path(entry.path), why))
            return entry.path + ": " + why;
    return {};
}

ModAdopt mod_probe_adoption(Net::Client& client, size_t moduleIndex, const XMS::Module& module,
    const XMS::Catalog::Index& catalog, const XMS::Catalog::Listing& listing, const ModLocalSnapshot& local,
    const xr_string& digest, const ModRelease::Descriptor& latest, const std::string& latestText, xr_string& reason,
    ModCandidate& taken)
{
    if (!local.extra.empty())
    {
        reason = "it holds " + local.extra + ", which no release carries";
        return ModAdopt::Declined;
    }
    const ModRelease::Version installed = ModRelease::ParseVersion(module.version);
    const ModRelease::Version released = ModRelease::ParseVersion(latest.version);
    if (!installed.valid || installed > released)
    {
        reason = "version " + module.version + " is not published";
        return ModAdopt::Declined;
    }
    if (installed < ModRelease::ParseVersion(listing.minVersion))
    {
        reason = "version " + module.version + " is below the lowest the catalog lists (" + listing.minVersion + ")";
        return ModAdopt::Declined;
    }

    xr_vector<ModCandidate> candidates;
    if (installed == released)
        candidates.push_back({latest, latestText, {}});
    else if (!mod_tagged_candidates(client, module, candidates))
        return ModAdopt::Unknown;
    if (candidates.empty())
    {
        reason = "no release of version " + module.version + " is published";
        return ModAdopt::Declined;
    }

    reason = "its files are not those of release " + module.version;
    for (ModCandidate& candidate : candidates)
    {
        xr_string error;
        if (candidate.descriptor.schema > ModRelease::SupportedSchema)
            continue;
        // the author's signature is what ties the index, and every file with it, to the catalog
        if (!XMS::Catalog::VerifySigned(candidate.text, listing.key, error))
        {
            reason = "release " + candidate.descriptor.version + " is not signed by the author's key the catalog names";
            continue;
        }
        ModReason unread;
        const auto index = mod_candidate_index(client, moduleIndex, module, candidate, unread);
        if (!index)
        {
            Msg("~ [mods] %s: the index of release %s could not be read - %s", module.id.c_str(),
                candidate.descriptor.version.c_str(), unread.text.c_str());
            return ModAdopt::Unknown;
        }
        if (mod_index_digest(*index) != digest)
            continue;
        reason = mod_adoption_refusal(catalog, listing, module, candidate.descriptor, *index);
        if (!reason.empty())
            return ModAdopt::Refused;
        taken = std::move(candidate);
        return ModAdopt::Adopted;
    }
    return ModAdopt::Declined;
}

void mod_set_hand_modified(size_t moduleIndex, bool modified)
{
    mod_set_status(moduleIndex, [modified](ModuleStatus& status) { status.handModified = modified; });
}

// One module installed by hand against the catalog, with the latest release the check has just
// fetched. Adopted, it is a catalog installation from here on: the rest of the check already
// holds its updates to the catalog's rules.
void mod_consider_adoption(Net::Client& client, size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& latest, const std::string& latestText)
{
    ModService& service = mod_service();
    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    if (!catalog || !mod_adoption_candidate(module))
        return;
    const XMS::Catalog::Listing* listing = catalog->Find(module.id);
    if (!listing)
        listing = catalog->FindWithdrawn(module.id);
    if (!listing)
        return;

    ModLocalSnapshot local;
    if (!mod_local_snapshot(moduleIndex, module, local))
        return;
    const xr_string digest = mod_local_digest(local);
    const xr_string basis = xr_string(std::to_string(catalog->serial).c_str()) + ":" + latest.index.sha256;
    const auto remember_serial = [&]
    {
        std::lock_guard lock(service.mutex);
        service.adoptSerials[moduleIndex] = catalog->serial;
    };

    for (const ModAdoptVerdict& verdict : service.adoptVerdicts)
    {
        if (verdict.id != module.id || verdict.digest != digest || verdict.basis != basis)
            continue;
        mod_save_local(service);
        mod_set_hand_modified(moduleIndex, verdict.modified);
        remember_serial();
        return;
    }

    xr_string reason;
    ModCandidate taken;
    const ModAdopt result = mod_probe_adoption(client, moduleIndex, module, *catalog, *listing, local, digest, latest,
        latestText, reason, taken);
    const auto stale = std::ranges::remove_if(service.adoptVerdicts, [&](const ModAdoptVerdict& verdict) { return verdict.id == module.id; });
    service.adoptVerdicts.erase(stale.begin(), stale.end());
    switch (result)
    {
    case ModAdopt::Unknown:
        break;
    case ModAdopt::Declined:
    case ModAdopt::Refused:
    {
        const bool modified = result == ModAdopt::Declined;
        Msg("* [mods] %s: installed by hand, %s - %s", module.id.c_str(),
            modified ? "not a release of the Mod Browser" : "a release the Mod Browser does not take", reason.c_str());
        service.adoptVerdicts.push_back({module.id, digest, basis, modified, reason});
        mod_set_hand_modified(moduleIndex, modified);
        remember_serial();
        break;
    }
    case ModAdopt::Adopted:
    {
        XMS::Catalog::MarkInstalled(module.id.c_str(), true);
        service.adoptions.emplace_back(std::format("a\t{}\t{}\t{}\t{:%F}", module.id.c_str(), taken.descriptor.version.c_str(),
            taken.descriptor.index.sha256.c_str(), std::chrono::system_clock::now()));
        Msg("* [mods] %s: installed by hand, release %s of the Mod Browser byte for byte (%s) - taken as installed through it",
            module.id.c_str(), taken.descriptor.version.c_str(), taken.tag.empty() ? "the latest release" : taken.tag.c_str());
        mod_set_hand_modified(moduleIndex, false);
        remember_serial();
        break;
    }
    }
    mod_save_local(service);
}

void mod_run_check(Net::Client& client)
{
    ModService& service = mod_service();
    XMS::DiscardUnarmedStaged();
    mod_sweep_fetched();

    const xr_vector<XMS::Module>& modules = XMS::Modules();
    for (size_t index = 0; index != modules.size() && !mod_stopped(); ++index)
    {
        {
            std::lock_guard lock(service.mutex);
            ModuleStatus& status = service.modules[index];
            if (status.state != State::Unchecked && status.state != State::CheckFailed)
                continue;
            status.state = State::Checking;
        }

        const XMS::Module& module = modules[index];
        ModRelease::Descriptor descriptor;
        ModReason reason;
        std::string text;
        const Net::Fetch fetched = mod_fetch_descriptor(client, module, descriptor, reason, &text);
        switch (fetched)
        {
        case Net::Fetch::Ok:
        {
            Msg("* [mods] %s: installed %s, released %s", module.id.c_str(), module.version.c_str(),
                descriptor.version.c_str());
            // first whose installation it is: an adopted module is checked as the catalog's below
            mod_consider_adoption(client, index, module, descriptor, text);
            if (mod_stopped())
            {
                mod_set_state(index, State::Unchecked);
                break;
            }
            // The same number is not yet "nothing new": the author may have taken that release
            // down and published it again. Worth a comparison only for a release this game can take -
            // and not for a copy installed by hand that is no release: what differs there is the
            // player's, and the release would overwrite it in the name of a fix.
            bool handModified = false;
            {
                std::lock_guard lock(service.mutex);
                handModified = service.modules[index].handModified;
            }
            if (ModRelease::ParseVersion(descriptor.version) == ModRelease::ParseVersion(module.version) &&
                !mod_release_blocked(descriptor) && !handModified)
            {
                u64 download = 0;
                const bool reissue = mod_reissued(client, index, module, descriptor, download);
                if (mod_stopped())
                {
                    mod_set_state(index, State::Unchecked);
                    break;
                }
                mod_evaluate(index, module.version, descriptor, download, reissue);
                if (reissue)
                    Msg("* [mods] %s: %s was published again with other content - about %llu of %llu byte(s) to download",
                        module.id.c_str(), descriptor.version.c_str(), static_cast<unsigned long long>(download),
                        static_cast<unsigned long long>(descriptor.PackageBytes()));
                break;
            }
            if (mod_evaluate(index, module.version, descriptor, descriptor.PackageBytes()))
                mod_size_offer(index, module, descriptor);
            break;
        }
        case Net::Fetch::NotFound:
            Msg("* [mods] %s: %s publishes no release for it", module.id.c_str(), module.update_github.c_str());
            mod_set_state(index, State::NoRelease);
            break;
        case Net::Fetch::Refused:
        case Net::Fetch::Failed:
            Msg("* [mods] %s: update check failed - %s", module.id.c_str(), reason.text.c_str());
            mod_set_state(index, State::CheckFailed, std::move(reason));
            break;
        }

        // an update of a catalog module is on offer only when the catalog takes it
        bool offered = false;
        {
            std::lock_guard lock(service.mutex);
            offered = service.modules[index].state == State::Available;
        }
        if (fetched == Net::Fetch::Ok && offered && mod_is_catalog(module))
        {
            if (ModReason refusal = mod_catalog_refusal(module, text, descriptor))
            {
                Msg("! [mods] %s: update %s refused - %s", module.id.c_str(), descriptor.version.c_str(), refusal.text.c_str());
                mod_set_state(index, State::Refused, std::move(refusal));
            }
        }
    }
}

bool mod_queue(ModService& service, size_t index)
{
    ModuleStatus& status = service.modules[index];
    if (status.state != State::Available && status.state != State::Failed)
        return false;
    status.state = State::Queued;
    status.message.clear();
    service.queue.push_back(index);
    return true;
}

// worker thread: what the console asked for, now that the check has an answer
void mod_queue_requests()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    // a request that arrived mid-pass reset modules this pass had already left behind; the pass
    // it asked for comes next and answers for all of them
    if (service.checkRequested)
        return;
    for (size_t index = 0; index != service.modules.size(); ++index)
    {
        const bool requested = service.requestedAll ||
            std::ranges::find(service.requestedIds, service.modules[index].id) != service.requestedIds.end();
        if (requested && service.modules[index].state == State::Available)
            mod_queue(service, index);
    }
    service.requestedAll = false;
    service.requestedIds.clear();
}

// ---- official modules (docs/dead-air/MOD_UPDATES.md 4.1) ---------------------------------------
//
// The list of every release of the official modules comes with the game's remote documents, signed
// by a key whose private half never leaves its publisher: neither a module nor the copy kept in the
// game's folder can make itself official.

constexpr pcstr kOfficialKey = "p256:8ncG852hqowKB3rMkgBzaJ9piw1S7nskH5gl00LTfl0Mc5G4Ww0tspFKlkiShSlSDPNn5FvqofvwbAc8kFYreQ";

// The signed list's content digests, one a line; false when there is no list this game can believe.
bool mod_official_list(xr_vector<xr_string>& out)
{
    const xr_string text = RemoteConfig::Text(RemoteConfig::Document::Official);
    if (text.empty())
        return false;
    XMS::Catalog::PublicKey key;
    XMS::Catalog::Signed parts;
    xr_string error;
    if (!XMS::Catalog::ParsePublicKey(kOfficialKey, key) || !XMS::Catalog::VerifySigned(text, key, error) ||
        !XMS::Catalog::SplitSigned(text, parts, error))
    {
        Msg("! [mods] the list of official modules is not believed: %s", error.c_str());
        return false;
    }
    for (std::string_view rest = parts.body; !rest.empty();)
    {
        const size_t end = rest.find('\n');
        const std::string_view line = Net::Trim(rest.substr(0, end));
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        if (line.size() == 64 && std::ranges::all_of(line, [](char c) { return std::isxdigit(u8(c)) != 0; }))
            out.push_back(xr_lowered(line));
    }
    std::ranges::sort(out);
    return true;
}

// Which installed modules are official: a module's files, hashed (the cache keeps what did not
// change), are a release whose digest the list holds, or the module is not official. Every module
// is hashed while the list holds anything: a list of bare digests names no module.
void mod_check_official()
{
    {
        std::lock_guard lock(mod_service().mutex);
        mod_service().officialRevision = RemoteConfig::Revision(RemoteConfig::Document::Official);
    }
    xr_vector<xr_string> list;
    const bool believed = mod_official_list(list) && !list.empty();
    const xr_vector<XMS::Module>& modules = XMS::Modules();
    bool hashed = false;
    for (size_t index = 0; index != modules.size() && !mod_stopped(); ++index)
    {
        const XMS::Module& module = modules[index];
        bool official = false;
        if (believed)
        {
            State state;
            ModReason reason;
            {
                std::lock_guard lock(mod_service().mutex);
                const ModuleStatus& status = mod_service().modules[index];
                state = status.state;
                reason = {status.failure, status.message};
            }
            ModLocalSnapshot local;
            const bool whole = mod_local_snapshot(index, module, local);
            mod_set_state(index, state, std::move(reason));
            if (!whole)
                return;
            hashed = true;
            const bool readable = local.files.size() < ModLocalMaximumFiles &&
                std::ranges::none_of(local.files, [](const ModLocalFile& f) { return f.sha256.empty(); });
            official = readable && std::ranges::binary_search(list, mod_local_digest(local));
            if (official)
                Msg("* [mods] %s: official", module.id.c_str());
        }
        mod_set_status(index, [official](ModuleStatus& status) { status.official = official; });
    }
    if (hashed)
        mod_save_local(mod_service());
}

// What the check was at is told as failed, and the next check asks again.
void mod_give_up_check(const ModReason& reason)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    for (ModuleStatus& status : service.modules)
        if (status.state == State::Checking || status.state == State::Preparing)
        {
            status.state = State::CheckFailed;
            status.failure = reason.failure;
            status.message = reason.text;
        }
}

// What the player stopped is as it was before he asked for it; the bytes that arrived stay for the next time.
void mod_take_back(ModService& service, size_t update, const xr_string& install)
{
    // it may have been over just before
    const auto over = [](const ModuleStatus& status)
    {
        return status.state != State::Queued && status.state != State::Preparing && status.state != State::Downloading &&
            status.state != State::Failed;
    };
    std::lock_guard lock(service.mutex);
    if (!install.empty())
    {
        std::erase_if(service.installs, [&](const ModuleStatus& status) { return status.id == install && !over(status); });
        return;
    }
    ModuleStatus& status = service.modules[update];
    if (over(status))
        return;
    status.state = State::Available;
    status.failure = Failure::None;
    status.message.clear();
}

void mod_worker()
{
    ModService& service = mod_service();
    Net::Client client = GameClient(ModTimeouts);
    for (;;)
    {
        size_t update = 0;
        bool check = false;
        xr_string install;
        std::optional<ModOffer> offer;
        {
            std::lock_guard lock(service.mutex);
            if (service.stop.stop_requested())
            {
                service.workerRunning = false;
                return;
            }
            service.task = std::stop_source();
            service.activeUpdate.reset();
            if (!service.queue.empty())
            {
                update = service.queue.front();
                service.queue.pop_front();
                service.activeUpdate = update;
            }
            else if (!service.installQueue.empty())
            {
                install = service.installQueue.front();
                service.installQueue.pop_front();
                service.activeInstall = install;
            }
            else if (service.checkRequested)
            {
                service.checkRequested = false;
                check = true;
            }
            else
            {
                if (service.stagedThisRun)
                    service.restartPrompt.store(true, std::memory_order_release);
                service.stagedThisRun = 0;
                // what the player asked for is done; the sizes of the offers give way to it one by one
                if (service.offers.empty())
                {
                    service.workerRunning = false;
                    return;
                }
                offer = std::move(service.offers.front());
                service.offers.pop_front();
            }
        }
        // A file that cannot be reached and a failed allocation end the one task, not the process.
        try
        {
            if (check)
            {
                mod_run_check(client);
                mod_check_official();
                mod_queue_requests();
            }
            else if (offer)
                mod_run_estimate(client, *offer);
            else if (!install.empty())
                mod_run_install(client, install);
            else
                mod_run_update(client, update);
        }
        catch (const std::exception& thrown)
        {
            Msg("! [mods] the %s was given up: %s", check ? "check" : offer ? "size of an update" : install.empty() ? "update" : "installation",
                thrown.what());
            const bool disk = dynamic_cast<const std::filesystem::filesystem_error*>(&thrown);
            ModReason reason{disk ? Failure::Disk : Failure::Unexpected, thrown.what()};
            if (check)
                mod_give_up_check(reason);
            else if (!offer)
                mod_set_state(install.empty() ? update : ModInstallSlot, State::Failed, std::move(reason));
        }
        if (!check && !offer && service.task.stop_requested())
            mod_take_back(service, update, install);
    }
}

pcstr mod_state_name(State state)
{
    switch (state)
    {
    case State::NoSource: return "no update source";
    case State::Unchecked: return "not checked";
    case State::Checking: return "checking";
    case State::Current: return "up to date";
    case State::NoRelease: return "no release";
    case State::Available: return "update available";
    case State::Blocked: return "update needs a newer game";
    case State::Refused: return "refused by the mod catalog's rules";
    case State::CheckFailed: return "check failed";
    case State::Queued: return "queued";
    case State::Preparing: return "verifying installed files";
    case State::Downloading: return "downloading";
    case State::Staged: return "staged for the next start";
    case State::Failed: return "update failed";
    }
    return "";
}

// main thread, with the mutex held
void mod_wake_worker(ModService& service)
{
    if (service.workerRunning)
        return;
    service.workerRunning = true;
    // a worker that cleared the flag has nothing left to do but return, and is waited for here
    service.worker = Threading::OwnThread("Module updates", &mod_worker);
}

// Why an installation cannot even start; with the mutex held.
ModReason mod_install_refusal(const ModService& service, pcstr moduleId)
{
    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    if (!catalog || !catalog->Find(moduleId))
        return mod_unlisted(catalog.get(), moduleId);
    if (const XMS::Module* installed = XMS::FindModule(moduleId))
    {
        if (XMS::Catalog::IsCatalogModule(*installed))
            return {Failure::Present, "the module is installed already"};
        return {Failure::Taken, "another module with this id is installed"};
    }
    // VirusTotal's block is final for an installation (MOD_CATALOG 11)
    if (const auto snapshot = ModCatalog::Current(); const ModCatalog::Entry* entry = snapshot->Find(moduleId))
    {
        if (entry->vt.verdict == ModCatalog::Verdict::Block)
            return {Failure::Flagged, "VirusTotal: flagged by " + (entry->vt.flaggedBy.empty() ? xr_string("antivirus engines") : entry->vt.flaggedBy)};
        if (!entry->revoked.empty())
            return {Failure::Rules, "withdrawn from the mod catalog: " + entry->revoked};
    }
    const bool underWay = std::ranges::any_of(service.installs, [moduleId](const ModuleStatus& status)
    {
        return status.id == moduleId && status.state != State::Failed && status.state != State::Refused && status.state != State::Blocked;
    });
    if (underWay)
        return {Failure::Present, "the module is being installed already"};
    return {};
}

void mod_initialize(ModService& service)
{
    if (service.initialized)
        return;
    service.initialized = true;
    for (const XMS::Module& module : XMS::Modules())
    {
        ModuleStatus status;
        status.id = module.id;
        // a folder with a broken manifest is listed under its folder name, which is not an id
        // anything can be asked about
        if (!ModRelease::ValidModuleId(module.id))
            status.state = State::NoSource;
        else if (XMS::StagedVersion(module.id.c_str(), status.version))
            status.state = State::Staged;
        else if (!module.update_github.empty())
            status.state = State::Unchecked;
        service.modules.emplace_back(std::move(status));
    }
    service.indexes.resize(service.modules.size());
    service.adoptSerials.assign(service.modules.size(), ModNotHeld);
}
}

pcstr ModUpdateService::Advice(Failure failure)
{
    switch (failure)
    {
    case Failure::None: break;
    case Failure::Network: return "st_mods_fail_network";
    case Failure::Server: return "st_mods_fail_server";
    case Failure::Space: return "st_mods_fail_space";
    case Failure::Disk: return "st_mods_fail_disk";
    case Failure::Damaged: return "st_mods_fail_damaged";
    case Failure::Rules: return "st_mods_fail_rules";
    case Failure::Unlisted: return "st_mods_fail_unlisted";
    case Failure::Moved: return "st_mods_fail_moved";
    case Failure::Flagged: return "st_mods_fail_flagged";
    case Failure::Present: return "st_mods_fail_present";
    case Failure::Taken: return "st_mods_fail_taken";
    case Failure::Unexpected: return "st_mods_fail_unexpected";
    }
    return "";
}

void ModUpdateService::CatalogRefreshed()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    // before the first check there is nothing to redo: that check holds every module against it
    if (service.stop.stop_requested() || !service.initialized)
        return;
    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    if (!catalog)
        return;
    bool again = false;
    const xr_vector<XMS::Module>& modules = XMS::Modules();
    for (size_t index = 0; index != service.modules.size() && index != modules.size(); ++index)
    {
        ModuleStatus& status = service.modules[index];
        if (service.adoptSerials[index] == catalog->serial || !mod_adoption_candidate(modules[index]))
            continue;
        // what is on its way stays so; an answer is asked again, now with the catalog to hold it against
        if (status.state == State::Current || status.state == State::NoRelease || status.state == State::Available ||
            status.state == State::Blocked || status.state == State::Refused || status.state == State::CheckFailed)
        {
            status.state = State::Unchecked;
            again = true;
        }
    }
    if (!again)
        return;
    Msg("* [mods] the catalog changed: modules installed by hand are held against it");
    service.checkRequested = true;
    mod_wake_worker(service);
}

void ModUpdateService::StartCheck()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    const bool pending = std::ranges::any_of(service.modules, [](const ModuleStatus& status)
    {
        return status.state == State::Unchecked || status.state == State::CheckFailed;
    });
    // official modules have no update source: the marks are worked out once per list a start sees
    const bool official = service.officialRevision != RemoteConfig::Revision(RemoteConfig::Document::Official);
    if (!pending && !official)
        return;
    service.checkRequested = true;
    mod_wake_worker(service);
}

void ModUpdateService::RecheckGameVersions()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    bool any = false;
    for (ModuleStatus& status : service.modules)
    {
        const bool judged = status.state == State::Blocked || (status.state == State::Available && !status.requiresGame.empty());
        if (!judged || (status.state == State::Blocked && status.requiresGame.empty()))
            continue;
        status.state = State::Unchecked;
        status.requiresGame.clear();
        any = true;
    }
    if (!any)
        return;
    service.checkRequested = true;
    mod_wake_worker(service);
}

bool ModUpdateService::StartUpdate(pcstr moduleId)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    for (size_t index = 0; index != service.modules.size(); ++index)
    {
        if (service.modules[index].id != moduleId)
            continue;
        if (!mod_queue(service, index))
            return false;
        mod_wake_worker(service);
        return true;
    }
    return false;
}

u32 ModUpdateService::StartUpdateAll()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    u32 queued = 0;
    for (size_t index = 0; index != service.modules.size(); ++index)
    {
        // a failed one is retried by its own button, not swept up with the rest
        if (service.modules[index].state == State::Available && mod_queue(service, index))
            ++queued;
    }
    if (queued)
        mod_wake_worker(service);
    return queued;
}

void ModUpdateService::RequestUpdate(pcstr moduleId)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    mod_log_disclaimer();
    if (moduleId && moduleId[0])
        service.requestedIds.emplace_back(moduleId);
    else
        service.requestedAll = true;
    // the request is a fresh start for a module that already has an answer
    for (ModuleStatus& status : service.modules)
    {
        const bool requested = service.requestedAll || status.id == moduleId;
        if (requested && (status.state == State::Failed || status.state == State::Current ||
                status.state == State::NoRelease || status.state == State::Blocked))
            status.state = State::Unchecked;
    }
    service.checkRequested = true;
    mod_wake_worker(service);
}

void ModUpdateService::LogStatus()
{
    const Snapshot snapshot = GetSnapshot();
    const xr_vector<XMS::Module>& modules = XMS::Modules();
    Msg("* [mods] %zu module(s)%s", snapshot.modules.size(), snapshot.busy ? ", working" : "");
    for (size_t index = 0; index != snapshot.modules.size() && index != modules.size(); ++index)
    {
        const ModuleStatus& status = snapshot.modules[index];
        Msg("*   %s %s: %s%s%s%s%s%s%s%s", status.id.c_str(), modules[index].version.c_str(), mod_state_name(status.state),
            status.version.empty() ? "" : " - ", status.version.c_str(),
            status.reissue ? " (the installed version, published again)" : "", status.message.empty() ? "" : " - ",
            status.message.c_str(), status.handModified ? ", installed by hand and modified" : "",
            XMS::Catalog::InstalledFromBrowser(status.id.c_str()) ? ", a Mod Browser installation" : "");
    }
}

bool ModUpdateService::RestartPromptPending()
{
    return mod_service().restartPrompt.load(std::memory_order_acquire);
}

void ModUpdateService::AcknowledgeRestartPrompt()
{
    mod_service().restartPrompt.store(false, std::memory_order_release);
}

bool ModUpdateService::RestartGame()
{
    // read by the new process before it applies staged updates, see XMS::InitializeAndMount
    Platform::set_variable("DAR_RELAUNCH_WAIT_PID", std::to_string(Platform::process_id()).c_str());
    if (ContentService::Relaunch())
        return true;
    Platform::set_variable("DAR_RELAUNCH_WAIT_PID", "");
    return false;
}

ModUpdateService::Failure ModUpdateService::StartInstall(pcstr moduleId)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    if (const ModReason refusal = mod_install_refusal(service, moduleId))
    {
        Msg("! [catalog] %s cannot be installed: %s", moduleId, refusal.text.c_str());
        return refusal.failure;
    }
    std::erase_if(service.installs, [moduleId](const ModuleStatus& status) { return status.id == moduleId; });
    ModuleStatus& status = service.installs.emplace_back();
    status.id = moduleId;
    status.state = State::Queued;
    service.installQueue.emplace_back(moduleId);
    mod_log_disclaimer();
    mod_wake_worker(service);
    return Failure::None;
}

void ModUpdateService::StopDownload(pcstr moduleId)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    const auto named = [moduleId](const ModuleStatus& status) { return status.id == moduleId; };
    const auto under_way = [](const ModuleStatus& status)
    { return status.state == State::Queued || status.state == State::Preparing || status.state == State::Downloading; };
    if (const auto install = std::ranges::find_if(service.installs, named); install != service.installs.end())
    {
        if (std::erase(service.installQueue, moduleId))
            service.installs.erase(install);
        else if (under_way(*install) && service.activeInstall == moduleId)
            service.task.request_stop();
        return;
    }
    const auto module = std::ranges::find_if(service.modules, named);
    if (module == service.modules.end())
        return;
    const size_t index = static_cast<size_t>(module - service.modules.begin());
    if (std::erase(service.queue, index))
        module->state = State::Available;
    else if (under_way(*module) && service.activeUpdate == index)
        service.task.request_stop();
}

bool ModUpdateService::StageRemoval(pcstr moduleId, xr_string& error)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    if (service.workerRunning && !service.queue.empty() && std::ranges::any_of(service.queue, [&](size_t index)
        { return index < service.modules.size() && service.modules[index].id == moduleId; }))
    {
        error = "the module is being updated";
        return false;
    }
    if (!XMS::StageRemoval(moduleId, error))
        return false;
    Msg("* [mods] %s: removed by the next start", moduleId);
    return true;
}

void ModUpdateService::CancelRemoval(pcstr moduleId)
{
    if (XMS::StagedAction(moduleId) == "remove")
        XMS::DiscardStaged(moduleId);
}

ModUpdateService::Snapshot ModUpdateService::GetSnapshot()
{
    ModService& service = mod_service();
    Snapshot snapshot;
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    snapshot.modules = service.modules;
    snapshot.installs = service.installs;
    snapshot.busy = service.workerRunning;
    snapshot.restartPrompt = service.restartPrompt.load(std::memory_order_acquire);
    for (xr_vector<ModuleStatus>* list : {&snapshot.modules, &snapshot.installs})
    {
        for (ModuleStatus& status : *list)
        {
            if (status.state != State::Preparing && status.state != State::Downloading)
                continue;
            if (list == &snapshot.installs && status.id != service.activeInstall)
                continue;
            status.downloadedBytes = service.progressDone.load(std::memory_order_acquire);
            status.totalBytes = service.progressTotal.load(std::memory_order_acquire);
        }
    }
    return snapshot;
}

void ModUpdateService::Shutdown()
{
    ModService& service = mod_service();
    service.stop.request_stop();
    {
        std::lock_guard lock(service.mutex);
        service.task.request_stop();
    }
    service.worker = {};
}
