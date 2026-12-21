// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "ModUpdateService.h"

#include "ContentService.h"
#include "ModCatalog.h"
#include "ModHttp.h"
#include "ModRelease.h"
#include "RemoteConfig.h"

#include "xrContentSync/ContentHash.h"
#include "xrCore/ProductVersion.h"
#include "xrCore/XMS/xms_catalog.h"
#include "xrCore/XMS/xms_core.h"
#include "xrEngine/XR_IOConsole.h"

// the player's word: releases made for a newer game are taken all the same (`mods_any_game_version`)
int g_mods_any_game_version = 0;

bool ModUpdateService::AnyGameVersion() { return g_mods_any_game_version != 0; }

void ModUpdateService::SetAnyGameVersion(bool on)
{
    if ((g_mods_any_game_version != 0) == on)
        return;
    g_mods_any_game_version = on ? 1 : 0;
    Console->Execute("cfg_save");
    Msg("* [mods] releases made for other game versions: %s", on ? "taken" : "refused");
    // what was blocked or available is judged again
    RecheckGameVersions();
}

#ifdef XR_PLATFORM_WINDOWS
#include <shellapi.h>
#include <winhttp.h>

#include <array>
#include <atomic>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace
{
using ModUpdateService::ModuleStatus;
using ModUpdateService::State;

constexpr std::wstring_view ModReleaseHost = L"https://github.com";
// consecutive failures a download survives without having finished a single file in between
constexpr unsigned ModDownloadAttempts = 5;
// Two wanted files this close inside a package travel in one request: on a slow line the bytes
// skipped between them cost about what another round trip through the redirects would.
constexpr u64 ModRangeGap = 256 * 1024;
// a module whose files were never held against a catalog in this process
constexpr u64 ModNotHeld = ~0ull;

// what the check learned about a release, kept for the update that usually follows
struct ModKnownIndex
{
    xr_string sha256;
    std::shared_ptr<const ModRelease::FileIndex> index;
};

// What comparing an installed module with a release of its own version found. The comparison
// reads the whole module, so its answer is kept for as long as it holds: the same release (the
// hash of its index) over the same installation (the manifest's size and time).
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
    u64 time{}; // FILETIME of the last write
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

struct ModService
{
    ~ModService()
    {
        stop.store(true, std::memory_order_release);
        if (worker.joinable())
            worker.join();
    }

    std::mutex mutex;
    xr_vector<ModuleStatus> modules;
    std::deque<size_t> queue;
    // Mod Browser installations: their statuses, the ones waiting, the one in flight
    xr_vector<ModuleStatus> installs;
    std::deque<xr_string> installQueue;
    xr_string activeInstall;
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
    // modules installed by hand (MOD_CATALOG 14.1): hashes, verdicts, adoptions - modules\.catalog\local.txt
    xr_vector<ModLocalFile> localFiles;
    xr_vector<ModAdoptVerdict> adoptVerdicts;
    xr_vector<xr_string> adoptions; // the file's "a" lines, verbatim
    bool localLoaded{};

    // per module, under the mutex: the catalog serial its files were last held against
    xr_vector<u64> adoptSerials;

    bool initialized{};
    std::atomic_bool stop{};
    std::atomic_bool restartPrompt{};
    std::atomic<u64> progressDone{};
    std::atomic<u64> progressTotal{};
    std::thread worker;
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

void mod_set_state(size_t index, State state, xr_string message = {})
{
    mod_set_status(index, [&](ModuleStatus& status)
    {
        status.state = state;
        status.message = std::move(message);
    });
}

bool mod_stopped() { return mod_service().stop.load(std::memory_order_acquire); }

std::wstring mod_widen(std::string_view text)
{
    // every string that reaches a URL here has already been held to an ASCII grammar
    return std::wstring(text.begin(), text.end());
}

std::filesystem::path mod_utf8_path(std::string_view text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(std::max(length, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return std::filesystem::path(std::move(wide)).make_preferred();
}

// QA only: a loopback stand-in for github.com, judged on the parsed host - the string
// "http://127.0.0.1:@evil.example/" starts with the right characters and points elsewhere.
std::wstring mod_qa_base()
{
    if (!Core.Params || !strstr(Core.Params, "-qa_update"))
        return {};
    std::array<wchar_t, 512> value{};
    const DWORD length = GetEnvironmentVariableW(L"DAR_QA_MOD_UPDATE_BASE", value.data(), static_cast<DWORD>(value.size()));
    if (!length || length >= value.size())
        return {};

    std::array<wchar_t, 256> host{};
    std::array<wchar_t, 8> user{};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUserName = user.data();
    parts.dwUserNameLength = static_cast<DWORD>(user.size());
    if (!WinHttpCrackUrl(value.data(), length, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTP || user[0])
        return {};
    if (_wcsicmp(host.data(), L"127.0.0.1") != 0 && _wcsicmp(host.data(), L"localhost") != 0)
        return {};

    std::wstring base(value.data(), length);
    while (!base.empty() && base.back() == L'/')
        base.pop_back();
    return base;
}

// The one URL shape of the contract: the asset of whatever release GitHub calls Latest.
std::wstring mod_asset_url(const xr_string& repository, const xr_string& asset)
{
    std::wstring url = mod_qa_base();
    if (url.empty())
        url = ModReleaseHost;
    return url.append(L"/").append(mod_widen(repository)).append(L"/releases/latest/download/").append(mod_widen(asset));
}

// The shared client (ModHttp): one session for a worker's whole run - WinHTTP pools connections
// per session, and an update made of ranged requests is mostly connection setup without that.
using ModHttpSession = ModHttp::Session;
using ModHttpGet = ModHttp::Request;
using ModFetch = ModHttp::Fetch;

// a small text asset, whole, into memory
ModFetch mod_fetch_text(ModHttpSession& session, const std::wstring& url, size_t limit, xr_string& body, xr_string& error)
{
    const ModFetch fetched = ModHttp::FetchText(session, url, limit, body, error, &mod_service().stop);
    if (fetched == ModFetch::Failed && error == "the answer is larger than allowed")
        error = "asset is larger than the contract allows";
    return fetched;
}

ModFetch mod_fetch_descriptor(ModHttpSession& session, const XMS::Module& module, ModRelease::Descriptor& descriptor,
    xr_string& error, xr_string* text = nullptr)
{
    xr_string body;
    const ModFetch fetched = mod_fetch_text(session, mod_asset_url(module.update_github, module.id + ".update.ltx"),
        ModRelease::MaximumDescriptorBytes, body, error);
    if (fetched != ModFetch::Ok)
        return fetched;
    if (text)
        *text = body;
    if (!ModRelease::ParseDescriptor(body, descriptor, error))
        return ModFetch::Failed;
    if (descriptor.id != module.id)
    {
        error = "descriptor belongs to another module";
        return ModFetch::Failed;
    }
    return ModFetch::Ok;
}

// The index the descriptor names: the one the check already fetched when it is still the same
// file, a fresh download otherwise.
std::shared_ptr<const ModRelease::FileIndex> mod_fetch_index(ModHttpSession& session, size_t moduleIndex,
    const XMS::Module& module, const ModRelease::Descriptor& descriptor, xr_string& error)
{
    ModKnownIndex scratch;
    ModKnownIndex& known = moduleIndex == ModInstallSlot ? scratch : mod_service().indexes[moduleIndex];
    if (known.index && known.sha256 == descriptor.index.sha256)
        return known.index;

    xr_string body;
    if (mod_fetch_text(session, mod_asset_url(module.update_github, descriptor.index.name),
            static_cast<size_t>(descriptor.index.size), body, error) != ModFetch::Ok)
    {
        if (error.empty())
            error = "release has no file index";
        return nullptr;
    }
    if (body.size() != descriptor.index.size || ContentHash::Buffer(body.data(), body.size()) != descriptor.index.sha256.c_str())
    {
        error = "file index does not match the descriptor";
        return nullptr;
    }

    auto index = std::make_shared<ModRelease::FileIndex>();
    if (!ModRelease::ParseFileIndex(body, descriptor, *index, error))
        return nullptr;
    known.sha256 = descriptor.index.sha256;
    known.index = index;
    return index;
}

// What the player is told before they press Update: the packed size of every file the module
// does not already hold under the same path and size. Cheap on purpose - no hashing at startup.
u64 mod_estimate_download(const XMS::Module& module, const ModRelease::FileIndex& index)
{
    const std::filesystem::path root(module.root.c_str());
    u64 bytes = 0;
    for (const ModRelease::FileEntry& entry : index.files)
    {
        std::error_code error;
        const u64 size = std::filesystem::file_size(root / mod_utf8_path(entry.path), error);
        // the manifest of another version is another file even when "1.0.0" became "1.0.1"
        // and the size stayed put
        if (error || size != entry.size || 0 == xr_stricmp(entry.path.c_str(), "mod.ltx"))
            bytes += entry.packed;
    }
    return bytes;
}

// ---- a release of the version that is already installed -----------------------------------
//
// An author who takes a release down and publishes the same version again means the players
// who have it to get the new files. Versions cannot tell the two releases apart; content can.

// <game>\modules\.update_state: "<id>\t<index sha256>\t<stamp>\t<same 0|1>\t<bytes>" per line
std::filesystem::path mod_verdict_file()
{
    return std::filesystem::path(XMS::StagedRoot().c_str()).parent_path().parent_path() / L".update_state";
}

void mod_load_verdicts(ModService& service)
{
    if (service.verdictsLoaded)
        return;
    service.verdictsLoaded = true;
    FILE* file = nullptr;
    if (_wfopen_s(&file, mod_verdict_file().c_str(), L"rb") || !file)
        return;
    char line[1024];
    while (fgets(line, sizeof(line), file) && service.verdicts.size() < 4096)
    {
        ModVerdict verdict;
        xr_string* fields[] = {&verdict.id, &verdict.index, &verdict.stamp};
        pcstr cursor = line;
        bool whole = true;
        for (xr_string* field : fields)
        {
            pcstr tab = strchr(cursor, '\t');
            if (!(whole = tab != nullptr))
                break;
            field->assign(cursor, tab);
            cursor = tab + 1;
        }
        unsigned same = 0;
        unsigned long long bytes = 0;
        if (!whole || sscanf_s(cursor, "%u\t%llu", &same, &bytes) != 2 || verdict.id.empty())
            continue;
        verdict.same = same != 0;
        verdict.bytes = bytes;
        service.verdicts.push_back(std::move(verdict));
    }
    fclose(file);
}

void mod_save_verdicts(const ModService& service)
{
    const std::filesystem::path path = mod_verdict_file();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    // a lost file costs one more comparison, so no temp-and-rename ceremony
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") || !file)
        return;
    for (const ModVerdict& verdict : service.verdicts)
        fprintf(file, "%s\t%s\t%s\t%u\t%llu\n", verdict.id.c_str(), verdict.index.c_str(), verdict.stamp.c_str(),
            verdict.same ? 1u : 0u, static_cast<unsigned long long>(verdict.bytes));
    fclose(file);
}

// Staging leaves the installed module where it is until the next start, and whether that start
// swaps it in is not known here. The verdict is dropped rather than guessed; the first check
// after the swap compares once and writes the true one.
void mod_forget_verdict(ModService& service, const xr_string& id)
{
    mod_load_verdicts(service);
    const auto stale = std::ranges::remove_if(service.verdicts, [&](const ModVerdict& verdict) { return verdict.id == id; });
    if (stale.empty())
        return;
    service.verdicts.erase(stale.begin(), stale.end());
    mod_save_verdicts(service);
}

xr_string mod_manifest_stamp(const XMS::Module& module)
{
    const std::filesystem::path manifest = std::filesystem::path(module.root.c_str()) / L"mod.ltx";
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
    const std::filesystem::path root(module.root.c_str());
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
        const std::string digest = ContentHash::File(path.wstring(), service.stop);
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
bool mod_reissued(ModHttpSession& session, size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& descriptor, u64& bytes)
{
    ModService& service = mod_service();
    mod_load_verdicts(service);
    const xr_string stamp = mod_manifest_stamp(module);
    for (const ModVerdict& verdict : service.verdicts)
    {
        if (verdict.id != module.id || stamp.empty() || verdict.stamp != stamp || verdict.index != descriptor.index.sha256)
            continue;
        bytes = verdict.bytes;
        return !verdict.same;
    }

    xr_string error;
    const auto files = mod_fetch_index(session, moduleIndex, module, descriptor, error);
    if (!files)
    {
        Msg("* [mods] %s: the release of the installed version could not be compared - %s", module.id.c_str(),
            error.c_str());
        return false;
    }
    mod_set_state(moduleIndex, State::Preparing);
    const ModCompare compared = mod_compare_installed(module, *files, bytes);
    if (compared == ModCompare::Cancelled)
        return false;

    if (compared == ModCompare::Same)
        Msg("* [mods] %s: the installed files are release %s", module.id.c_str(), descriptor.version.c_str());
    if (!stamp.empty())
    {
        const auto stale = std::ranges::remove_if(service.verdicts, [&](const ModVerdict& verdict) { return verdict.id == module.id; });
        service.verdicts.erase(stale.begin(), stale.end());
        service.verdicts.push_back({module.id, descriptor.index.sha256, stamp, compared == ModCompare::Same, bytes});
        mod_save_verdicts(service);
    }
    return compared == ModCompare::Differs;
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
// not below the lowest listed version, signed by the author key the catalog names. Empty = taken.
xr_string mod_catalog_refusal(const XMS::Module& module, std::string_view text, const ModRelease::Descriptor& descriptor)
{
    const std::shared_ptr<const XMS::Catalog::Index> index = XMS::Catalog::Current();
    const XMS::Catalog::Listing* listing = index ? index->Find(module.id) : nullptr;
    // the catalog checks no release of a withdrawn module, so none is taken
    if (!listing && XMS::Catalog::Withdrawn(module))
        return ModWithdrawnByAuthor;
    if (!listing)
        return index ? "the mod catalog no longer lists this module" : "the mod catalog has not been loaded yet";
    if (0 != xr_stricmp(listing->github.c_str(), module.update_github.c_str()))
        return "the catalog names another repository for this module";
    if (const XMS::Catalog::Revocation* revoked = index->Revoked(module.id, descriptor.version, listing->key.id))
        return "withdrawn from the mod catalog: " + (revoked->reason.empty() ? xr_string("no reason given") : revoked->reason);
    if (ModRelease::ParseVersion(descriptor.version) < ModRelease::ParseVersion(listing->minVersion))
        return "below the lowest version the catalog lists (" + listing->minVersion + ")";
    xr_string error;
    if (!XMS::Catalog::VerifySigned(text, listing->key, error))
        return "not signed by the author's key the catalog names (" + error + ")";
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

bool mod_sleep(unsigned milliseconds)
{
    for (unsigned elapsed = 0; elapsed < milliseconds && !mod_stopped(); elapsed += 100)
        Sleep(100);
    return !mod_stopped();
}

// A hard link where the volume has them: the staged module is the installed one plus what
// changed, and copying the unchanged gigabytes to say so would be the slow part of an update.
bool mod_reuse_file(const std::filesystem::path& source, const std::filesystem::path& target, bool& linksWork)
{
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (linksWork && CreateHardLinkW(target.c_str(), source.c_str(), nullptr))
        return true;
    if (linksWork && GetLastError() == ERROR_ALREADY_EXISTS)
        return false;
    linksWork = false;
    return CopyFileW(source.c_str(), target.c_str(), TRUE) != FALSE;
}

// Installed files by content. Only files whose size the release names are read at all, and what
// comes back is what was actually hashed just now - nothing on disk is taken on trust.
bool mod_hash_installed(const std::filesystem::path& root, const ModRelease::FileIndex& index,
    std::unordered_map<std::string, std::filesystem::path>& byHash)
{
    ModService& service = mod_service();
    std::unordered_set<u64> sizes;
    for (const ModRelease::FileEntry& entry : index.files)
        sizes.insert(entry.size);

    std::vector<std::pair<std::filesystem::path, u64>> candidates;
    u64 total = 0;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error))
    {
        std::error_code entryError;
        if (!it->is_regular_file(entryError))
            continue;
        const u64 size = it->file_size(entryError);
        if (entryError || !sizes.contains(size))
            continue;
        candidates.emplace_back(it->path(), size);
        total += size;
    }

    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(total, std::memory_order_release);
    for (const auto& [path, size] : candidates)
    {
        const std::string digest = ContentHash::File(path.wstring(), service.stop);
        if (mod_stopped())
            return false;
        if (!digest.empty())
            byHash.try_emplace(digest, path);
        service.progressDone.fetch_add(size, std::memory_order_acq_rel);
    }
    return true;
}

enum class ModRead
{
    Done,
    Network,  // worth another attempt
    Rejected  // the bytes arrived and are wrong: another attempt would fetch the same ones
};

// The file a package download is in the middle of. It outlives a dropped connection: the sink
// keeps its unpacking state, so the next request asks for the byte after the last one it took.
struct ModTransfer
{
    ModRelease::FileSink sink;
    size_t next{};   // first wanted file that is not finished
    u64 taken{};     // packed bytes of that file already fed to the sink
    bool open{};
    unsigned failures{};
};

// Consumes one ranged response: skips to each wanted file in turn and feeds it to the sink.
ModRead mod_read_span(ModHttpGet& request, u64 position, const xr_vector<const ModRelease::FileEntry*>& wanted,
    size_t last, const std::filesystem::path& payload, ModTransfer& transfer, xr_string& error)
{
    ModService& service = mod_service();
    std::vector<u8> buffer(256 * 1024);

    // pulls exactly `count` bytes off the response, handing each piece to `consume`
    const auto pull = [&](u64 count, const auto& consume)
    {
        while (count)
        {
            if (mod_stopped())
                return ModRead::Network;
            DWORD received = 0;
            const DWORD want = static_cast<DWORD>(std::min<u64>(count, buffer.size()));
            if (!request.Read(buffer.data(), want, received) || !received)
            {
                error = "download was interrupted";
                return ModRead::Network;
            }
            if (!consume(buffer.data(), received))
                return ModRead::Rejected;
            count -= received;
            position += received;
        }
        return ModRead::Done;
    };

    while (transfer.next <= last)
    {
        const ModRelease::FileEntry& entry = *wanted[transfer.next];
        const u64 resumeAt = entry.offset + transfer.taken;
        if (resumeAt < position)
        {
            error = "file index names overlapping data";
            return ModRead::Rejected;
        }
        ModRead result = pull(resumeAt - position, [](const u8*, DWORD) { return true; });
        if (result != ModRead::Done)
            return result;

        if (!transfer.open && !transfer.sink.Open(payload / mod_utf8_path(entry.path), entry, error))
            return ModRead::Rejected;
        transfer.open = true;
        result = pull(entry.packed - transfer.taken, [&](const u8* data, DWORD size)
        {
            // bytes that arrived are progress: a long file on a bad line is not a failing one
            transfer.failures = 0;
            transfer.taken += size;
            service.progressDone.fetch_add(size, std::memory_order_acq_rel);
            return transfer.sink.Append(data, size, error);
        });
        if (result != ModRead::Done)
            return result;
        if (!transfer.sink.Finish(error))
            return ModRead::Rejected;

        transfer.open = false;
        transfer.taken = 0;
        ++transfer.next;
    }
    return ModRead::Done;
}

// Everything one package has to give, in ascending order of offset.
bool mod_fetch_package(ModHttpSession& session, const std::wstring& canonicalUrl,
    const xr_vector<const ModRelease::FileEntry*>& wanted, const std::filesystem::path& payload, xr_string& error)
{
    // The storage URL the first request was redirected to answers ranged requests directly,
    // which saves two redirects per request. It is signed and expires, so a refusal from it
    // just sends the next request the long way round again.
    std::wstring directUrl;
    ModTransfer transfer;
    while (transfer.next != wanted.size())
    {
        if (transfer.failures == ModDownloadAttempts || (transfer.failures && !mod_sleep(500u << transfer.failures)) ||
            mod_stopped())
        {
            if (mod_stopped())
                error = "cancelled";
            return false;
        }

        size_t last = transfer.next;
        const u64 begin = wanted[last]->offset + transfer.taken;
        u64 end = wanted[last]->offset + wanted[last]->packed;
        while (last + 1 != wanted.size() && wanted[last + 1]->offset <= end + ModRangeGap)
        {
            ++last;
            end = std::max(end, wanted[last]->offset + wanted[last]->packed);
        }

        ModHttpGet request;
        const bool direct = !directUrl.empty();
        // an empty file is a span of no bytes, which no Range header can spell
        if (!request.Send(session, direct ? directUrl : canonicalUrl, begin, std::max(end, begin + 1), error))
        {
            directUrl.clear();
            ++transfer.failures;
            continue;
        }

        u64 position = 0;
        const bool partial = request.Status() == HTTP_STATUS_PARTIAL_CONTENT && request.RangeStart(position) && position <= begin;
        // 416 is what a range starting at the very end of a package gets: only empty files
        const bool nothingToRead = request.Status() == 416 && end == begin;
        if (!partial && !nothingToRead && request.Status() != HTTP_STATUS_OK)
        {
            error = "HTTP " + xr_string(std::to_string(request.Status()).c_str());
            if (direct)
                directUrl.clear();
            else if (request.Status() == HTTP_STATUS_NOT_FOUND)
                return false;
            else
                ++transfer.failures;
            continue;
        }
        if (nothingToRead)
            position = begin;
        else if (!partial)
            position = 0; // the whole package from its first byte: what is not wanted gets skipped
        if (!direct)
            directUrl = request.FinalUrl();

        switch (mod_read_span(request, position, wanted, last, payload, transfer, error))
        {
        case ModRead::Done: break;
        case ModRead::Network: ++transfer.failures; break;
        case ModRead::Rejected: return false;
        }
    }
    return true;
}

bool mod_stage(ModHttpSession& session, size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& descriptor, const ModRelease::FileIndex& index, xr_string& error, bool catalog,
    bool install, bool& refused)
{
    ModService& service = mod_service();
    refused = false;
    if (catalog)
    {
        error = mod_catalog_index_refusal(descriptor, index);
        if (!error.empty())
        {
            refused = true;
            return false;
        }
    }
    const std::filesystem::path installed(module.root.c_str());
    const std::filesystem::path staging = std::filesystem::path(XMS::StagedRoot().c_str()) / module.id.c_str();
    const std::filesystem::path payload = staging / L"payload";

    XMS::DiscardStaged(module.id.c_str());
    std::error_code fileError;
    std::filesystem::create_directories(payload, fileError);
    if (fileError)
    {
        error = "could not create the staging folder";
        return false;
    }

    std::unordered_map<std::string, std::filesystem::path> byHash;
    if (!mod_hash_installed(installed, index, byHash))
    {
        error = "cancelled";
        return false;
    }

    // Reuse what is already here, under whatever path the new version wants it. Of the rest,
    // one file per distinct content is fetched; its other paths are filled from that copy.
    xr_vector<xr_vector<const ModRelease::FileEntry*>> wanted(descriptor.packages.size());
    xr_vector<const ModRelease::FileEntry*> repeats;
    std::unordered_map<std::string, const ModRelease::FileEntry*> fetching;
    bool linksWork = true;
    u64 reusedFiles = 0, downloadBytes = 0, writeBytes = 0;
    for (const ModRelease::FileEntry& entry : index.files)
    {
        if (const auto local = byHash.find(entry.sha256.c_str()); local != byHash.end())
        {
            if (!mod_reuse_file(local->second, payload / mod_utf8_path(entry.path), linksWork))
            {
                error = "could not carry an installed file over";
                return false;
            }
            ++reusedFiles;
        }
        else if (!fetching.try_emplace(entry.sha256.c_str(), &entry).second)
            repeats.push_back(&entry);
        else
        {
            wanted[entry.package].push_back(&entry);
            downloadBytes += entry.packed;
            writeBytes += entry.size;
        }
    }
    for (const ModRelease::FileEntry* entry : repeats)
        writeBytes += entry->size;

    ULARGE_INTEGER available{};
    if (GetDiskFreeSpaceExW(staging.c_str(), &available, nullptr, nullptr) && available.QuadPart < writeBytes)
    {
        error = "not enough free disk space";
        return false;
    }

    Msg("* [mods] %s: %llu of %zu file(s) already here, downloading %llu byte(s)", module.id.c_str(),
        static_cast<unsigned long long>(reusedFiles), index.files.size(), static_cast<unsigned long long>(downloadBytes));
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(downloadBytes, std::memory_order_release);
    mod_set_state(moduleIndex, State::Downloading);

    for (size_t package = 0; package != wanted.size(); ++package)
    {
        if (wanted[package].empty())
            continue;
        std::ranges::sort(wanted[package], {}, &ModRelease::FileEntry::offset);
        if (!mod_fetch_package(session, mod_asset_url(module.update_github, descriptor.packages[package].name),
                wanted[package], payload, error))
            return false;
    }
    for (const ModRelease::FileEntry* entry : repeats)
    {
        const std::filesystem::path source = payload / mod_utf8_path(fetching[entry->sha256.c_str()]->path);
        if (!mod_reuse_file(source, payload / mod_utf8_path(entry->path), linksWork))
        {
            error = "could not write a module file";
            return false;
        }
    }

    xr_string id, version;
    if (!ModRelease::ReadManifestIdentity(payload / L"mod.ltx", id, version) || id != module.id ||
        ModRelease::ParseVersion(version) != ModRelease::ParseVersion(descriptor.version))
    {
        error = "release does not hold the module and version its descriptor names";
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
                error = entry.path + ": " + why;
                refused = true;
                return false;
            }
        }
    }
    return install ? XMS::MarkStagedInstall(module.id.c_str(), descriptor.version.c_str(), error) :
                     XMS::MarkStagedReady(module.id.c_str(), descriptor.version.c_str(), error);
}

void mod_run_update(ModHttpSession& session, size_t index)
{
    const XMS::Module& module = XMS::Modules()[index];
    ModService& service = mod_service();
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(0, std::memory_order_release);
    mod_set_state(index, State::Preparing);

    // Fetched again rather than kept from the check: the assets are addressed through
    // "latest", and a release published in between would answer with another version's files.
    ModRelease::Descriptor descriptor;
    xr_string error, text;
    const ModFetch fetched = mod_fetch_descriptor(session, module, descriptor, error, &text);
    if (fetched != ModFetch::Ok)
    {
        Msg("! [mods] %s: update failed - %s", module.id.c_str(), error.c_str());
        mod_set_state(index, fetched == ModFetch::NotFound ? State::NoRelease : State::Failed, std::move(error));
        return;
    }
    const bool catalog = mod_is_catalog(module);
    // the check has usually compared already, and then this is a lookup
    u64 reissueBytes = 0;
    const bool reissue = ModRelease::ParseVersion(descriptor.version) == ModRelease::ParseVersion(module.version) &&
        mod_reissued(session, index, module, descriptor, reissueBytes);
    if (mod_stopped() || !mod_evaluate(index, module.version, descriptor, descriptor.PackageBytes(), reissue))
        return;
    if (catalog)
    {
        xr_string refusal = mod_catalog_refusal(module, text, descriptor);
        if (!refusal.empty())
        {
            Msg("! [mods] %s: update %s refused - %s", module.id.c_str(), descriptor.version.c_str(), refusal.c_str());
            mod_set_state(index, State::Refused, std::move(refusal));
            return;
        }
    }

    mod_set_state(index, State::Preparing);
    bool refused = false;
    const auto files = mod_fetch_index(session, index, module, descriptor, error);
    if (files && mod_stage(session, index, module, descriptor, *files, error, catalog, false, refused))
    {
        Msg("* [mods] %s: %s staged, applied by the next start", module.id.c_str(), descriptor.version.c_str());
        mod_forget_verdict(service, module.id);
        mod_set_state(index, State::Staged);
        std::lock_guard lock(service.mutex);
        ++service.stagedThisRun;
        return;
    }

    XMS::DiscardStaged(module.id.c_str());
    Msg("! [mods] %s: update %s - %s", module.id.c_str(), refused ? "refused" : "failed", error.c_str());
    mod_set_state(index, refused ? State::Refused : State::Failed, std::move(error));
}

// A module the catalog lists, installed from nothing: its live release, the catalog's rules,
// the same staging as an update with no installed files to reuse.
void mod_run_install(ModHttpSession& session, const xr_string& id)
{
    ModService& service = mod_service();
    service.progressDone.store(0, std::memory_order_release);
    service.progressTotal.store(0, std::memory_order_release);
    mod_set_state(ModInstallSlot, State::Preparing);

    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    const XMS::Catalog::Listing* listing = catalog ? catalog->Find(id) : nullptr;
    xr_string error;
    if (!listing || XMS::FindModule(id.c_str()))
    {
        error = listing                           ? "the module is installed already" :
            catalog && catalog->FindWithdrawn(id) ? ModWithdrawnByAuthor :
                                                    "the mod catalog does not list this module";
        Msg("! [mods] %s: installation failed - %s", id.c_str(), error.c_str());
        mod_set_state(ModInstallSlot, State::Failed, std::move(error));
        return;
    }
    XMS::Module module;
    module.id = id;
    module.update_github = listing->github;

    ModRelease::Descriptor descriptor;
    xr_string text;
    const ModFetch fetched = mod_fetch_descriptor(session, module, descriptor, error, &text);
    if (fetched != ModFetch::Ok)
    {
        if (fetched == ModFetch::NotFound)
            error = "the module's repository publishes no release";
        Msg("! [mods] %s: installation failed - %s", id.c_str(), error.c_str());
        mod_set_state(ModInstallSlot, State::Failed, std::move(error));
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
    xr_string refusal = mod_catalog_refusal(module, text, descriptor);
    if (!refusal.empty())
    {
        Msg("! [mods] %s: installation of %s refused - %s", id.c_str(), descriptor.version.c_str(), refusal.c_str());
        mod_set_state(ModInstallSlot, State::Refused, std::move(refusal));
        return;
    }
    mod_set_status(ModInstallSlot, [&](ModuleStatus& status) { status.version = descriptor.version; });

    bool refused = false;
    const auto files = mod_fetch_index(session, ModInstallSlot, module, descriptor, error);
    if (files && mod_stage(session, ModInstallSlot, module, descriptor, *files, error, true, true, refused))
    {
        Msg("* [mods] %s: %s staged for installation by the next start", id.c_str(), descriptor.version.c_str());
        mod_set_state(ModInstallSlot, State::Staged);
        std::lock_guard lock(service.mutex);
        ++service.stagedThisRun;
        return;
    }
    XMS::DiscardStaged(id.c_str());
    Msg("! [mods] %s: installation %s - %s", id.c_str(), refused ? "refused" : "failed", error.c_str());
    mod_set_state(ModInstallSlot, refused ? State::Refused : State::Failed, std::move(error));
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
    return std::filesystem::path(XMS::Catalog::CacheRoot().c_str()) / L"local.txt";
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

void mod_load_local(ModService& service)
{
    if (service.localLoaded)
        return;
    service.localLoaded = true;
    FILE* file = nullptr;
    if (_wfopen_s(&file, mod_local_file().c_str(), L"rb") || !file)
        return;
    std::array<char, 4096> buffer{};
    xr_vector<std::string_view> fields;
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), file) && service.localFiles.size() < ModLocalMaximumFiles * 4)
    {
        std::string_view line(buffer.data());
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.remove_suffix(1);
        if (line.starts_with("f\t") && mod_split_tabs(line.substr(2), 5, fields))
        {
            ModLocalFile entry;
            entry.id = fields[0];
            entry.path = fields[4];
            entry.sha256 = fields[3];
            if (sscanf_s(xr_string(fields[1]).c_str(), "%llu", &entry.size) == 1 &&
                sscanf_s(xr_string(fields[2]).c_str(), "%llu", &entry.time) == 1 && entry.sha256.size() == 64)
                service.localFiles.push_back(std::move(entry));
        }
        else if (line.starts_with("v\t") && mod_split_tabs(line.substr(2), 5, fields))
            service.adoptVerdicts.push_back(
                {xr_string(fields[0]), xr_string(fields[1]), xr_string(fields[2]), fields[3] == "d", xr_string(fields[4])});
        else if (line.starts_with("a\t"))
            service.adoptions.emplace_back(line);
    }
    fclose(file);
}

void mod_save_local(const ModService& service)
{
    const std::filesystem::path path = mod_local_file();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    // a lost file costs hashing the modules once more, nothing else
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") || !file)
        return;
    fputs("xms-local 1\n", file);
    for (const xr_string& line : service.adoptions)
        fprintf(file, "%s\n", line.c_str());
    // what is kept of a module that is gone would only ever be read for another module of its id
    for (const ModAdoptVerdict& verdict : service.adoptVerdicts)
        if (XMS::FindModule(verdict.id.c_str()))
            fprintf(file, "v\t%s\t%s\t%s\t%s\t%s\n", verdict.id.c_str(), verdict.digest.c_str(), verdict.basis.c_str(),
                verdict.modified ? "d" : "r", verdict.reason.c_str());
    for (const ModLocalFile& entry : service.localFiles)
        if (XMS::FindModule(entry.id.c_str()))
            fprintf(file, "f\t%s\t%llu\t%llu\t%s\t%s\n", entry.id.c_str(), static_cast<unsigned long long>(entry.size),
                static_cast<unsigned long long>(entry.time), entry.sha256.c_str(), entry.path.c_str());
    fclose(file);
}

xr_string mod_utf8(std::wstring_view wide)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    xr_string out(static_cast<size_t>(std::max(length, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), length, nullptr, nullptr);
    return out;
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

void mod_walk_local(const std::wstring& root, const std::wstring& relative, ModLocalSnapshot& out, u32 depth)
{
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileExW((root + relative + L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
        nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        const std::wstring_view name(data.cFileName);
        if (name == L"." || name == L"..")
            continue;
        const bool folder = data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        if (!folder && (0 == _wcsicmp(data.cFileName, L"Thumbs.db") || 0 == _wcsicmp(data.cFileName, L"desktop.ini")))
            continue;
        const std::wstring path = relative + data.cFileName;
        const bool tooling = name.front() == L'.' ||
            (data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT));
        if (tooling || depth > 64 || out.files.size() >= ModLocalMaximumFiles)
        {
            if (out.extra.empty())
                out.extra = mod_utf8(path);
            continue;
        }
        if (folder)
        {
            mod_walk_local(root, path + L"\\", out, depth + 1);
            continue;
        }
        ModLocalFile& file = out.files.emplace_back();
        file.path = mod_utf8(path);
        std::ranges::replace(file.path, '\\', '/');
        file.size = (static_cast<u64>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        file.time = (static_cast<u64>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

// The module's files with their hashes: from the cache where size and time still hold, hashed
// otherwise. False when cancelled.
bool mod_local_snapshot(size_t moduleIndex, const XMS::Module& module, ModLocalSnapshot& out)
{
    ModService& service = mod_service();
    mod_load_local(service);
    const std::wstring root = std::filesystem::path(module.root.c_str()).wstring();
    mod_walk_local(root.ends_with(L'\\') ? root : root + L"\\", L"", out, 0);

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
        file.sha256 = ContentHash::File((std::filesystem::path(root) / mod_utf8_path(file.path)).wstring(), service.stop).c_str();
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
    return ContentHash::Buffer(text.data(), text.size()).c_str();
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

// An asset of the release tagged `tag`, where the "latest" address cannot reach an older release.
std::wstring mod_tagged_asset_url(const xr_string& repository, const xr_string& tag, const xr_string& asset)
{
    std::wstring url = mod_qa_base();
    if (url.empty())
        url = ModReleaseHost;
    return url.append(L"/").append(mod_widen(repository)).append(L"/releases/download/").append(mod_widen(tag))
        .append(L"/").append(mod_widen(asset));
}

// A release that may be the one on the disk: its descriptor, verbatim for the signature, and the
// tag it was reached under - empty for the latest release.
struct ModCandidate
{
    ModRelease::Descriptor descriptor;
    xr_string text;
    xr_string tag;
};

// The release of one version. A version is tagged v<version>, or v<version>-r<N> when it
// went out again after a deletion, and never has two releases of one version out (MOD_UPDATES 2.5);
// the game reads no release list, so it asks for those names until one answers. False when the
// network failed - nothing is concluded from that.
bool mod_tagged_candidates(ModHttpSession& session, const XMS::Module& module, xr_vector<ModCandidate>& out)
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
        xr_string error;
        switch (mod_fetch_text(session, mod_tagged_asset_url(module.update_github, tag, module.id + ".update.ltx"),
            ModRelease::MaximumDescriptorBytes, candidate.text, error))
        {
        case ModFetch::NotFound: continue;
        case ModFetch::Failed:
            Msg("~ [mods] %s: release %s could not be read - %s", module.id.c_str(), tag.c_str(), error.c_str());
            return false;
        case ModFetch::Ok: break;
        }
        if (!ModRelease::ParseDescriptor(candidate.text, candidate.descriptor, error) || candidate.descriptor.id != module.id ||
            ModRelease::ParseVersion(candidate.descriptor.version) != ModRelease::ParseVersion(module.version))
            continue;
        candidate.tag = std::move(tag);
        out.push_back(std::move(candidate));
        break;
    }
    return !mod_stopped();
}

// The index a candidate names, checked against the descriptor's size and SHA-256.
std::shared_ptr<const ModRelease::FileIndex> mod_candidate_index(ModHttpSession& session, size_t moduleIndex,
    const XMS::Module& module, const ModCandidate& candidate, xr_string& error)
{
    if (candidate.tag.empty())
        return mod_fetch_index(session, moduleIndex, module, candidate.descriptor, error);
    const ModRelease::Descriptor& descriptor = candidate.descriptor;
    xr_string body;
    if (mod_fetch_text(session, mod_tagged_asset_url(module.update_github, candidate.tag, descriptor.index.name),
            static_cast<size_t>(descriptor.index.size), body, error) != ModFetch::Ok)
    {
        if (error.empty())
            error = "release has no file index";
        return nullptr;
    }
    if (body.size() != descriptor.index.size || ContentHash::Buffer(body.data(), body.size()) != descriptor.index.sha256.c_str())
    {
        error = "file index does not match the descriptor";
        return nullptr;
    }
    auto index = std::make_shared<ModRelease::FileIndex>();
    if (!ModRelease::ParseFileIndex(body, descriptor, *index, error))
        return nullptr;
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
    const std::filesystem::path root(module.root.c_str());
    for (const ModRelease::FileEntry& entry : index.files)
        if (!ModRelease::CatalogFileAllowed(root / mod_utf8_path(entry.path), why))
            return entry.path + ": " + why;
    return {};
}

ModAdopt mod_probe_adoption(ModHttpSession& session, size_t moduleIndex, const XMS::Module& module,
    const XMS::Catalog::Index& catalog, const XMS::Catalog::Listing& listing, const ModLocalSnapshot& local,
    const xr_string& digest, const ModRelease::Descriptor& latest, const xr_string& latestText, xr_string& reason,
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
    else if (!mod_tagged_candidates(session, module, candidates))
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
        const auto index = mod_candidate_index(session, moduleIndex, module, candidate, error);
        if (!index)
        {
            Msg("~ [mods] %s: the index of release %s could not be read - %s", module.id.c_str(),
                candidate.descriptor.version.c_str(), error.c_str());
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
void mod_consider_adoption(ModHttpSession& session, size_t moduleIndex, const XMS::Module& module,
    const ModRelease::Descriptor& latest, const xr_string& latestText)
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
    const ModAdopt result = mod_probe_adoption(session, moduleIndex, module, *catalog, *listing, local, digest, latest,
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
        SYSTEMTIME now{};
        GetSystemTime(&now);
        string32 date{};
        xr_sprintf(date, "%04u-%02u-%02u", now.wYear, now.wMonth, now.wDay);
        service.adoptions.push_back("a\t" + module.id + "\t" + taken.descriptor.version + "\t" +
            taken.descriptor.index.sha256 + "\t" + date);
        Msg("* [mods] %s: installed by hand, release %s of the Mod Browser byte for byte (%s) - taken as installed through it",
            module.id.c_str(), taken.descriptor.version.c_str(), taken.tag.empty() ? "the latest release" : taken.tag.c_str());
        mod_set_hand_modified(moduleIndex, false);
        remember_serial();
        break;
    }
    }
    mod_save_local(service);
}

void mod_run_check(ModHttpSession& session)
{
    ModService& service = mod_service();
    XMS::DiscardUnarmedStaged();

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
        xr_string error, text;
        const ModFetch fetched = mod_fetch_descriptor(session, module, descriptor, error, &text);
        switch (fetched)
        {
        case ModFetch::Ok:
        {
            Msg("* [mods] %s: installed %s, released %s", module.id.c_str(), module.version.c_str(),
                descriptor.version.c_str());
            // first whose installation it is: an adopted module is checked as the catalog's below
            mod_consider_adoption(session, index, module, descriptor, text);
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
                const bool reissue = mod_reissued(session, index, module, descriptor, download);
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
            if (!mod_evaluate(index, module.version, descriptor, descriptor.PackageBytes()))
                break;
            // An update on offer comes with its size. The index is what knows it; without one
            // the offer still stands and quotes the packages whole.
            xr_string indexError;
            if (const auto files = mod_fetch_index(session, index, module, descriptor, indexError))
            {
                const u64 download = mod_estimate_download(module, *files);
                mod_set_status(index, [&](ModuleStatus& status) { status.totalBytes = download; });
                Msg("* [mods] %s: about %llu of %llu byte(s) to download", module.id.c_str(),
                    static_cast<unsigned long long>(download), static_cast<unsigned long long>(descriptor.PackageBytes()));
            }
            break;
        }
        case ModFetch::NotFound:
            Msg("* [mods] %s: %s publishes no release for it", module.id.c_str(), module.update_github.c_str());
            mod_set_state(index, State::NoRelease);
            break;
        case ModFetch::Failed:
            Msg("* [mods] %s: update check failed - %s", module.id.c_str(), error.c_str());
            mod_set_state(index, State::CheckFailed, std::move(error));
            break;
        }

        // an update of a catalog module is on offer only when the catalog takes it
        bool offered = false;
        {
            std::lock_guard lock(service.mutex);
            offered = service.modules[index].state == State::Available;
        }
        if (fetched == ModFetch::Ok && offered && mod_is_catalog(module))
        {
            xr_string refusal = mod_catalog_refusal(module, text, descriptor);
            if (!refusal.empty())
            {
                Msg("! [mods] %s: update %s refused - %s", module.id.c_str(), descriptor.version.c_str(), refusal.c_str());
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
        std::string_view line = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.remove_suffix(1);
        if (line.empty() || line.front() == ';' || line.front() == '[')
            continue;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (line.size() == 64 && std::ranges::all_of(line, [](char c) { return std::isxdigit(u8(c)) != 0; }))
        {
            xr_string digest(line);
            for (char& c : digest)
                c = static_cast<char>(std::tolower(u8(c)));
            out.push_back(std::move(digest));
        }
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
            {
                std::lock_guard lock(mod_service().mutex);
                state = mod_service().modules[index].state;
            }
            ModLocalSnapshot local;
            const bool whole = mod_local_snapshot(index, module, local);
            mod_set_state(index, state);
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

void mod_worker()
{
    ModService& service = mod_service();
    ModHttpSession session;
    for (;;)
    {
        size_t update = 0;
        bool check = false;
        xr_string install;
        {
            std::lock_guard lock(service.mutex);
            if (mod_stopped())
            {
                service.workerRunning = false;
                return;
            }
            if (!service.queue.empty())
            {
                update = service.queue.front();
                service.queue.pop_front();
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
                service.workerRunning = false;
                return;
            }
        }
        if (check)
        {
            mod_run_check(session);
            mod_check_official();
            mod_queue_requests();
        }
        else if (!install.empty())
            mod_run_install(session, install);
        else
            mod_run_update(session, update);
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
    // a worker that cleared the flag has nothing left to do but return
    if (service.worker.joinable())
        service.worker.join();
    service.workerRunning = true;
    service.worker = std::thread(mod_worker);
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

void ModUpdateService::CatalogRefreshed()
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    // before the first check there is nothing to redo: that check holds every module against it
    if (mod_stopped() || !service.initialized)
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
    SetEnvironmentVariableW(L"DAR_RELAUNCH_WAIT_PID", std::to_wstring(GetCurrentProcessId()).c_str());
    if (!ContentService::Relaunch())
    {
        SetEnvironmentVariableW(L"DAR_RELAUNCH_WAIT_PID", nullptr);
        return false;
    }
    Console->Execute("quit");
    return true;
}

bool ModUpdateService::OpenWebsite(pcstr moduleId)
{
    const XMS::Module* module = XMS::FindModule(moduleId);
    if (!module || !XMS::ValidWebsite(module->website.c_str()))
        return false;
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", mod_widen(module->website).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return result > 32;
}

bool ModUpdateService::StartInstall(pcstr moduleId, xr_string& error)
{
    ModService& service = mod_service();
    std::lock_guard lock(service.mutex);
    mod_initialize(service);
    const std::shared_ptr<const XMS::Catalog::Index> catalog = XMS::Catalog::Current();
    if (!moduleId || !catalog || !catalog->Find(moduleId))
    {
        error = moduleId && catalog && catalog->FindWithdrawn(moduleId) ? ModWithdrawnByAuthor :
                                                                          "the mod catalog does not list this module";
        return false;
    }
    if (const XMS::Module* installed = XMS::FindModule(moduleId))
    {
        error = XMS::Catalog::IsCatalogModule(*installed) ? "the module is installed already" :
                                                            "another module with this id is installed";
        return false;
    }
    // VirusTotal's block is final for an installation (MOD_CATALOG 11)
    if (const auto snapshot = ModCatalog::Current(); const ModCatalog::Entry* entry = snapshot->Find(moduleId))
    {
        if (entry->vt.verdict == ModCatalog::Verdict::Block)
        {
            error = "VirusTotal: flagged by " + (entry->vt.flaggedBy.empty() ? xr_string("antivirus engines") : entry->vt.flaggedBy);
            return false;
        }
        if (!entry->revoked.empty())
        {
            error = "withdrawn from the mod catalog: " + entry->revoked;
            return false;
        }
    }
    const auto existing = std::ranges::find(service.installs, xr_string(moduleId), &ModuleStatus::id);
    if (existing != service.installs.end())
    {
        const State state = existing->state;
        if (state != State::Failed && state != State::Refused && state != State::Blocked)
        {
            error = "the module is being installed already";
            return false;
        }
        service.installs.erase(existing);
    }
    ModuleStatus& status = service.installs.emplace_back();
    status.id = moduleId;
    status.state = State::Queued;
    service.installQueue.emplace_back(moduleId);
    mod_log_disclaimer();
    mod_wake_worker(service);
    return true;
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

void ModUpdateService::LogDisclaimer() { mod_log_disclaimer(); }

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
    service.stop.store(true, std::memory_order_release);
    if (service.worker.joinable())
        service.worker.join();
}
#else
void ModUpdateService::StartCheck() {}
void ModUpdateService::RecheckGameVersions() {}
void ModUpdateService::CatalogRefreshed() {}
bool ModUpdateService::StartUpdate(pcstr) { return false; }
u32 ModUpdateService::StartUpdateAll() { return 0; }
void ModUpdateService::RequestUpdate(pcstr) {}
void ModUpdateService::LogStatus() {}
bool ModUpdateService::RestartPromptPending() { return false; }
void ModUpdateService::AcknowledgeRestartPrompt() {}
bool ModUpdateService::RestartGame() { return false; }
bool ModUpdateService::OpenWebsite(pcstr) { return false; }
bool ModUpdateService::StartInstall(pcstr, xr_string& error) { error = "not supported on this platform"; return false; }
bool ModUpdateService::StageRemoval(pcstr, xr_string& error) { error = "not supported on this platform"; return false; }
void ModUpdateService::CancelRemoval(pcstr) {}
void ModUpdateService::LogDisclaimer() {}
ModUpdateService::Snapshot ModUpdateService::GetSnapshot() { return {}; }
void ModUpdateService::Shutdown() {}
#endif
