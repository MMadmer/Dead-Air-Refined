// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "UpdateService.h"
#include "GameClient.h"
#include "ModOptOut.h"

#include "xrCore/ProductVersion.h"
#include "xrEngine/Engine.h"

#include "xrContentSync/AssetClient.h"
#include "xrContentSync/ContentDownload.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/ContentResolver.h"
#include "xrContentSync/ContentState.h"
#include "xrContentSync/EngineUpdate.h"
#include "xrNet/Hash.h"
#include "xrNet/Json.h"

// Console-backed user switch for the MAJOR-release notice only, registered as
// `dar_major_update_notice` (console_commands.cpp) so the options system persists it like any
// other setting. Ordinary updates are never gated on it.
int g_dar_major_update_notice = 1;

#include <shellapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
constexpr std::string_view ReleasesUrl =
    "https://api.github.com/repos/MMadmer/Dead-Air-Refined/releases?per_page=30";
constexpr pcstr UpdateAssetPrefix = "Dead-Air-Refined-";
// The complete payload, for a manual install and for every update: a client reads the files it
// lacks out of it by range (EngineUpdate.h). The name is the one every client since 1.0 has looked
// for; it is what keeps an installation on any earlier 1.x build able to find the next release
// at all, so it is not renamed.
constexpr pcstr FullAssetSuffix = "-Update.zip";
// The ways from other files to the ones of the full archive (UpdatePack.h), for the clients that
// know them. An update without it fetches whole files.
constexpr pcstr PackAssetSuffix = "-Update.pack";
// What the client writes the delta into, next to where a downloaded archive would land.
constexpr pcstr DeltaArchiveSuffix = "-Update_Delta.zip";
// A delta that would fetch most of the archive anyway is not worth its extra requests.
constexpr double DeltaWorthRatio = 0.9;
// The target version's content manifest, published alongside the installers. It is the one
// asset a client reads before deciding anything, which is why it cannot live only inside a
// payload the client has not applied yet.
constexpr pcstr ContentManifestAssetSuffix = "-content-manifest.txt";
// The assets repository, pinned in shipped code - a manifest's own repo= line is
// informational, and taking the download host from a downloaded file would let whoever
// wrote it choose where the next gigabytes come from.
constexpr pcstr AssetsRepository = "MMadmer/Dead-Air-Refined_Assets";
constexpr size_t MaximumApiResponseBytes = 4 * 1024 * 1024;
constexpr u64 MaximumManifestBytes = 16 * 1024 * 1024;

struct SemanticVersion
{
    u32 major{};
    u32 minor{};
    u32 patch{};

    auto operator<=>(const SemanticVersion&) const = default;
};

struct ReleaseAsset
{
    std::string name;
    std::string url;
    std::string digest;
    u64 size{};
};

struct Release
{
    std::string tag;
    std::string body;
    std::string url;
    bool draft{};
    bool prerelease{};
    std::vector<ReleaseAsset> assets;
};

struct ServiceState
{
    std::atomic<UpdateService::State> state{UpdateService::State::Idle};
    std::atomic<u64> downloadedBytes{};
    std::atomic<u64> totalBytes{};
    std::atomic_bool started{};
    std::atomic_bool majorDismissed{};
    // The updater is on its way and the game is quitting: a second click must not try to copy
    // over an updater that is already running and report the update as failed.
    std::atomic_bool applying{};
    std::atomic<UpdateService::Payload> payload{UpdateService::Payload::Full};
    std::mutex dataMutex;
    std::string version;
    std::string message;
    std::string changesEn;
    std::string changesRu;
    ReleaseAsset contentManifest;
    // The release offered. The worker's alone: one thread of this service runs at a time.
    std::unique_ptr<EngineUpdate> engine;
    std::string fullDigest;
    std::string fullName;
    // What the content of its version adds to the update itself.
    u64 contentBytes{};
    std::string themeEn;
    std::string themeRu;
    std::string majorVersion;
    std::string majorUrl;
    std::string majorThemeEn;
    std::string majorThemeRu;
    std::string majorChangesEn;
    std::string majorChangesRu;
    std::string digest;
    std::filesystem::path archivePath;
    std::jthread worker;
};

ServiceState& service()
{
    static ServiceState instance;
    return instance;
}

bool parse_releases(std::string_view source, std::vector<Release>& releases)
{
    const std::optional<Net::Json> list = Net::Json::Parse(source);
    if (!list || !list->Is(Net::Json::Type::Array))
        return false;
    for (const Net::Json& item : list->Items())
    {
        Release& release = releases.emplace_back(item.Text("tag_name"), item.Text("body"), item.Text("html_url"),
            item.Bool("draft"), item.Bool("prerelease"));
        if (const Net::Json* assets = item.Find("assets"))
            for (const Net::Json& asset : assets->Items())
                release.assets.emplace_back(asset.Text("name"), asset.Text("browser_download_url"), asset.Text("digest"),
                    asset.Unsigned("size").value_or(0));
    }
    return true;
}

std::optional<SemanticVersion> parse_version(std::string_view value)
{
    SemanticVersion version;
    std::array<u32*, 3> components{&version.major, &version.minor, &version.patch};
    for (size_t index = 0; index != components.size(); ++index)
    {
        const size_t separator = value.find('.');
        const std::string_view component = separator == std::string_view::npos ? value : value.substr(0, separator);
        if (component.empty())
            return std::nullopt;
        const auto [end, error] = std::from_chars(
            component.data(), component.data() + component.size(), *components[index]);
        if (error != std::errc{} || end != component.data() + component.size())
            return std::nullopt;
        if (index + 1 == components.size())
        {
            if (separator != std::string_view::npos)
                return std::nullopt;
        }
        else
        {
            if (separator == std::string_view::npos)
                return std::nullopt;
            value.remove_prefix(separator + 1);
        }
    }
    return version;
}

std::wstring utf8_to_wide(std::string_view value)
{
    if (value.empty())
        return {};
    const int length = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0)
        return {};
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::filesystem::path game_directory()
{
    std::vector<wchar_t> path(32768);
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length == path.size())
        return {};
    return std::filesystem::path(std::wstring(path.data(), length)).parent_path();
}

// QA only: a stand-in for the release list on this computer.
std::string qa_api_url()
{
    if (!Core.Params || !strstr(Core.Params, "-qa_update"))
        return {};
    std::array<char, 2048> value{};
    const DWORD length = GetEnvironmentVariableA("DAR_QA_UPDATE_API", value.data(), static_cast<DWORD>(value.size()));
    std::string url = length < value.size() ? value.data() : "";
    return Net::LoopbackAddress(url) ? url : std::string();
}

bool query_releases(const std::stop_token& stop, std::vector<Release>& releases, std::string& error)
{
    using namespace std::chrono_literals;
    Net::Client client = GameClient({5s, 10s, 15s, 30s});
    std::string url = qa_api_url();
    if (url.empty())
        url = ReleasesUrl;

    std::string body;
    const Net::Fetch fetched = Net::FetchText(client, {.url = std::move(url),
        .headers = {{"Accept", "application/vnd.github+json"}, {"X-GitHub-Api-Version", "2022-11-28"}}},
        MaximumApiResponseBytes, body, error, stop);
    if (fetched != Net::Fetch::Ok)
    {
        error = "GitHub did not give the release list: " + (fetched == Net::Fetch::NotFound ? "HTTP 404" : error);
        return false;
    }
    if (!parse_releases(body, releases))
    {
        error = "GitHub returned an invalid release list";
        return false;
    }
    return true;
}

bool valid_digest(std::string_view digest)
{
    constexpr std::string_view prefix = "sha256:";
    if (!digest.starts_with(prefix) || digest.size() != prefix.size() + 64)
        return false;
    return std::ranges::all_of(digest.substr(prefix.size()), [](unsigned char character)
    {
        return std::isxdigit(character) != 0;
    });
}

std::string_view trim_markdown_line(std::string_view line)
{
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t' || line.front() == '\r'))
        line.remove_prefix(1);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
        line.remove_suffix(1);
    return line;
}

// The optional headline of a release, shown above the change list. Lives in its own section
// inside the language block; a release without one simply has no section and the dialogs drop
// the line. The first non-empty, non-bullet line under the heading is the theme.
std::string extract_release_theme(
    std::string_view body, std::string_view languageHeading, std::string_view themeHeading)
{
    bool inLanguage = false;
    bool inTheme = false;
    while (!body.empty())
    {
        const size_t end = body.find('\n');
        const std::string_view line = trim_markdown_line(body.substr(0, end));
        if (end == std::string_view::npos)
            body = {};
        else
            body.remove_prefix(end + 1);

        if (line.starts_with("## "))
        {
            if (inTheme)
                return {}; // the section ended without any text in it
            if (!inLanguage)
                inLanguage = line == languageHeading;
            else if (line == themeHeading)
                inTheme = true;
            else if (line == "## EN" || line == "## RU")
                return {}; // the language block ended
            continue;
        }

        if (!inTheme || line.empty())
            continue;
        // A bullet here means the section holds a list, not a headline - not a theme.
        if ((line[0] == '*' || line[0] == '-') && line.size() > 1 && line[1] == ' ')
            return {};

        constexpr size_t MaximumThemeBytes = 256;
        if (line.size() > MaximumThemeBytes)
            return {};
        return std::string(line.data(), line.size());
    }
    return {};
}

std::string extract_release_changes(std::string_view body, std::string_view languageHeading,
    std::string_view changesHeading, std::string_view themeHeading)
{
    enum class ParseState
    {
        SeekingLanguage,
        SeekingChanges,
        Collecting
    };

    ParseState state = ParseState::SeekingLanguage;
    std::string result;
    while (!body.empty())
    {
        const size_t end = body.find('\n');
        const std::string_view line = trim_markdown_line(body.substr(0, end));
        if (end == std::string_view::npos)
            body = {};
        else
            body.remove_prefix(end + 1);

        if (line.starts_with("## "))
        {
            if (state == ParseState::SeekingLanguage)
            {
                if (line == languageHeading)
                    state = ParseState::SeekingChanges;
            }
            else if (state == ParseState::SeekingChanges && line == changesHeading)
                state = ParseState::Collecting;
            // The theme section may sit between the language heading and the changes; step
            // over it instead of treating it as the end of the block.
            else if (state == ParseState::SeekingChanges && line == themeHeading)
                continue;
            else
                break;
            continue;
        }

        if (state != ParseState::Collecting || line.size() < 3 ||
            !((line[0] == '*' || line[0] == '-') && line[1] == ' '))
        {
            continue;
        }

        constexpr size_t MaximumChangelogBytes = 32 * 1024;
        const std::string_view item = trim_markdown_line(line.substr(2));
        const size_t extraBytes = item.size() + (result.empty() ? 2 : 4);
        if (item.empty() || result.size() + extraBytes > MaximumChangelogBytes)
            continue;
        if (!result.empty())
            result.append("\\n");
        result.append("- ");
        result.append(item.data(), item.size());
    }
    return result;
}

std::string utf8_to_windows_1251(std::string_view value)
{
    const std::wstring wide = utf8_to_wide(value);
    if (wide.empty())
        return {};

    const int length = WideCharToMultiByte(1251, WC_NO_BEST_FIT_CHARS, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, "?", nullptr);
    if (length <= 0)
        return {};

    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(1251, WC_NO_BEST_FIT_CHARS, wide.data(), static_cast<int>(wide.size()),
        result.data(), length, "?", nullptr);
    return result;
}

// The hash of a digest as GitHub writes it, "sha256:<hex>", in the case Net::Hex writes.
std::string sha256_of(const std::string& digest)
{
    std::string hash = digest.empty() ? digest : digest.substr(xr_strlen("sha256:"));
    std::ranges::transform(hash, hash.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return hash;
}

const ReleaseAsset* find_asset(const Release& release, pcstr suffix)
{
    const std::string expectedName = UpdateAssetPrefix + release.tag + suffix;
    const auto asset = std::ranges::find_if(release.assets, [&](const ReleaseAsset& candidate)
    {
        return candidate.name == expectedName && candidate.size && !candidate.url.empty() &&
            valid_digest(candidate.digest);
    });
    return asset == release.assets.end() ? nullptr : &*asset;
}

// The version whose patch the applier refused: what it did not receive was not what the
// installation held. The full archive is the answer then.
std::string patch_rejected_version()
{
    const std::filesystem::path marker = game_directory() / L".dead-air-x64" / L"patch-rejected.txt";
    std::ifstream input(marker, std::ios::binary);
    if (!input)
        return {};
    std::string value;
    std::getline(input, value);
    while (!value.empty() && (value.back() == '\r' || value.back() == '\n'))
        value.pop_back();
    return value;
}

struct UpdateChoice
{
    Release release;
    ReleaseAsset full;
    ReleaseAsset pack; // without a name when the release publishes none
    // Empty when the release publishes no manifest - an older release, or one cut before the
    // content system. The update is still offerable; the launched build simply repairs.
    ReleaseAsset contentManifest;
};

// The ordinary offer, deliberately confined to the installed MAJOR line. Crossing a major is
// not an update - it is a separate product install - so it is reported through select_major
// instead and never downloaded in place.
std::optional<UpdateChoice> select_update(const std::vector<Release>& releases, const SemanticVersion& current)
{
    const Release* selectedRelease = nullptr;
    const ReleaseAsset* selectedAsset = nullptr;
    SemanticVersion selectedVersion = current;
    for (const Release& release : releases)
    {
        if (release.draft || release.prerelease)
            continue;
        const auto version = parse_version(release.tag);
        if (!version || version->major != current.major || *version <= selectedVersion)
            continue;

        // The full archive is what makes a release offerable at all: every installation can
        // take it.
        const ReleaseAsset* full = find_asset(release, FullAssetSuffix);
        if (!full)
            continue;

        selectedVersion = *version;
        selectedRelease = &release;
        selectedAsset = full;
    }

    if (!selectedRelease)
        return std::nullopt;

    UpdateChoice choice{*selectedRelease, *selectedAsset};
    if (const ReleaseAsset* manifest = find_asset(*selectedRelease, ContentManifestAssetSuffix))
        choice.contentManifest = *manifest;
    if (const ReleaseAsset* pack = find_asset(*selectedRelease, PackAssetSuffix))
        choice.pack = *pack;
    return choice;
}

// The highest release above the installed major line, whatever assets it carries: the notice
// only points the player at the release page.
const Release* select_major(const std::vector<Release>& releases, const SemanticVersion& current)
{
    const Release* selected = nullptr;
    SemanticVersion best{};
    for (const Release& release : releases)
    {
        if (release.draft || release.prerelease || release.url.empty())
            continue;
        const auto version = parse_version(release.tag);
        if (!version || version->major <= current.major)
            continue;
        if (!selected || best < *version)
        {
            best = *version;
            selected = &release;
        }
    }
    return selected;
}

u64 estimate_content(const std::stop_token& stop, const std::filesystem::path& root, const ReleaseAsset& manifestAsset,
    const std::string& version);

void set_state(UpdateService::State state, std::string message = {})
{
    ServiceState& instance = service();
    {
        std::lock_guard lock(instance.dataMutex);
        instance.message = std::move(message);
    }
    instance.state.store(state, std::memory_order_release);
}

std::filesystem::path update_cache(const std::filesystem::path& root) { return root / L".dead-air-x64" / L"update-cache"; }

// What earlier updates left: the finish stage leaves a folder a scanner would not let go of, and a
// check that measured content leaves the target's folder. Of the version still offered the bytes
// already fetched stay, so its download goes on where it stopped.
void sweep_update_cache(const std::filesystem::path& root, const std::string& offered)
{
    const auto remove_entries = [](const std::filesystem::path& folder, const auto& stays)
    {
        std::vector<std::filesystem::path> entries;
        std::error_code error;
        for (std::filesystem::directory_iterator entry(folder, error), last; !error && entry != last; entry.increment(error))
            if (!stays(entry->path()))
                entries.push_back(entry->path());
        for (const std::filesystem::path& entry : entries)
            std::filesystem::remove_all(entry, error);
    };
    const std::filesystem::path kept = utf8_to_wide(offered);
    remove_entries(update_cache(root), [&](const std::filesystem::path& path) { return path.filename() == kept; });
    if (!kept.empty())
        remove_entries(update_cache(root) / kept, [](const std::filesystem::path& path)
        { return path.extension() == L".data" || path.extension() == L".ranges"; });
}

EngineUpdate::Asset engine_asset(const ReleaseAsset& asset)
{
    return {asset.name, asset.url, asset.size, sha256_of(asset.digest)};
}

EngineUpdate::Release engine_release(const UpdateChoice& choice)
{
    EngineUpdate::Release release{choice.release.tag, engine_asset(choice.full), engine_asset(choice.pack), {}};
    // <release downloads>/<tag>/<asset>: the other releases lie beside this one.
    std::string downloads = release.archive.url;
    for (unsigned part = 0; part != 2; ++part)
        downloads.resize(downloads.find_last_of('/') == std::string::npos ? 0 : downloads.find_last_of('/'));
    if (!downloads.empty())
        release.elsewhere = [downloads](const std::string& tag, const std::string& asset)
        { return downloads + "/" + tag + "/" + asset; };
    return release;
}

void check_worker(const std::stop_token& stop)
{
    std::vector<Release> releases;
    std::string error;
    if (!query_releases(stop, releases, error))
    {
        Msg("* Update check skipped: %s", error.c_str());
        set_state(UpdateService::State::CheckFailed, std::move(error));
        return;
    }

    const auto current = parse_version(DeadAirRefined::Version);
    if (!current)
    {
        error = "The installed version is not valid SemVer";
        Msg("! Update check skipped: %s", error.c_str());
        set_state(UpdateService::State::CheckFailed, std::move(error));
        return;
    }

    ServiceState& instance = service();

    // The major notice is decided on its own and survives a "no update" verdict: the two
    // answers are independent.
    if (const Release* major = select_major(releases, *current))
    {
        std::lock_guard lock(instance.dataMutex);
        instance.majorVersion = major->tag;
        instance.majorUrl = major->url;
        instance.majorThemeEn = extract_release_theme(major->body, "## EN", "## Theme");
        instance.majorThemeRu = utf8_to_windows_1251(
            extract_release_theme(major->body, "## RU", "## Тема"));
        instance.majorChangesEn = extract_release_changes(major->body, "## EN", "## Changes", "## Theme");
        instance.majorChangesRu = utf8_to_windows_1251(
            extract_release_changes(major->body, "## RU", "## Изменения", "## Тема"));
        Msg("* Major release announced: %s (installed %s)", major->tag.c_str(), DeadAirRefined::Version);
    }

    if (releases.empty())
    {
        Msg("* Update check completed: no published releases");
        set_state(UpdateService::State::Current);
        return;
    }

    const auto update = select_update(releases, *current);
    if (!update)
    {
        if (const std::filesystem::path root = game_directory(); !root.empty())
            sweep_update_cache(root, {});
        Msg("* Update check completed: version %s is current", DeadAirRefined::Version);
        set_state(UpdateService::State::Current);
        return;
    }

    const UpdateChoice& choice = *update;
    const std::filesystem::path root = game_directory();
    auto payload = UpdateService::Payload::Full;
    u64 payloadBytes = choice.full.size;
    if (!root.empty())
    {
        sweep_update_cache(root, choice.release.tag);
        instance.engine = std::make_unique<EngineUpdate>(engine_release(choice), root, update_cache(root) / utf8_to_wide(choice.release.tag));
        EngineUpdate& engine = *instance.engine;
        payloadBytes = engine.WholeBytes();

        std::string reason;
        if (patch_rejected_version() == choice.release.tag)
            Msg("* Update delta not available (a patch to this version was refused), the whole archive will be fetched");
        else if (!engine.Prepare(stop, reason))
            Msg("* Update delta not available (%s), the whole archive will be fetched", reason.c_str());
        else
        {
            const u64 bytes = engine.DownloadBytes();
            Msg("* Update delta: %zu of %zu file(s) differ, %llu of %llu byte(s) to fetch", engine.Differing(),
                engine.Declared(), static_cast<unsigned long long>(bytes), static_cast<unsigned long long>(choice.full.size));
            Msg("* Update delta: %s", engine.Describe().c_str());
            if (bytes < DeltaWorthRatio * static_cast<double>(payloadBytes))
            {
                payload = UpdateService::Payload::Delta;
                payloadBytes = bytes;
            }
        }
    }

    {
        std::lock_guard lock(instance.dataMutex);
        instance.version = update->release.tag;
        instance.themeEn = extract_release_theme(update->release.body, "## EN", "## Theme");
        instance.themeRu = utf8_to_windows_1251(
            extract_release_theme(update->release.body, "## RU", "## Тема"));
        instance.changesEn = extract_release_changes(update->release.body, "## EN", "## Changes", "## Theme");
        instance.changesRu = utf8_to_windows_1251(
            extract_release_changes(update->release.body, "## RU", "## Изменения", "## Тема"));
        instance.contentManifest = choice.contentManifest;
        instance.fullDigest = choice.full.digest;
        instance.fullName = choice.full.name;
        instance.contentBytes = 0;
        instance.message.clear();
    }
    instance.payload.store(payload, std::memory_order_release);
    instance.totalBytes.store(payloadBytes, std::memory_order_release);
    instance.downloadedBytes.store(0, std::memory_order_release);
    Msg("* Update available: %s -> %s, %s, %llu byte(s) of update", DeadAirRefined::Version, choice.release.tag.c_str(),
        payload == UpdateService::Payload::Delta ? "delta of the full archive" : choice.full.name.c_str(),
        static_cast<unsigned long long>(payloadBytes));
    Msg("* Update changelog: EN %zu bytes, RU %zu bytes",
        instance.changesEn.size(), instance.changesRu.size());
    instance.state.store(UpdateService::State::Available, std::memory_order_release);

    // The content the new version adds is measured after the offer is up, not before it: on a
    // release that changed a large bundle that reads the revision on disk, which takes seconds.
    // The window shows the size grow when it is known; taking the offer first stops it.
    const u64 contentBytes = root.empty() ? 0 : estimate_content(stop, root, choice.contentManifest, choice.release.tag);
    if (contentBytes && !stop.stop_requested())
    {
        {
            std::lock_guard lock(instance.dataMutex);
            instance.contentBytes = contentBytes;
        }
        instance.totalBytes.store(payloadBytes + contentBytes, std::memory_order_release);
    }
}

// The small file every update reads before anything is decided: checked against its digest, then
// written at once.
bool download_manifest(const std::stop_token& stop, const ReleaseAsset& manifest, const std::filesystem::path& destination,
    std::string& error)
{
    if (manifest.size > MaximumManifestBytes)
    {
        error = "it is larger than allowed";
        return false;
    }
    std::string text;
    Net::Client client = AssetClient();
    Net::Asset asset{manifest.url, manifest.size};
    const Net::Outcome outcome = Net::FetchRange(client, asset, 0, manifest.size, [&](const u8* data, size_t length)
    {
        text.append(reinterpret_cast<const char*>(data), length);
        return true;
    }, stop, error);
    if (outcome != Net::Outcome::Done)
        return false;
    if (Net::HashText(text.data(), text.size()) != sha256_of(manifest.digest))
    {
        error = "it does not match its published checksum";
        return false;
    }
    std::error_code ignored;
    std::filesystem::create_directories(destination.parent_path(), ignored);
    std::ofstream file(destination, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (file.fail())
        error = "it could not be written";
    return !file.fail();
}

// What the incoming version's content adds to the download: its manifest, against what is in
// database\ now, rebuilds counted at what they fetch. Zero when nothing is missing, or when the
// question cannot be answered now - the download then simply finds out.
u64 estimate_content(const std::stop_token& stop, const std::filesystem::path& root, const ReleaseAsset& manifestAsset,
    const std::string& version)
{
    if (manifestAsset.url.empty())
        return 0;

    ContentPaths::Layout paths;
    paths.root = root;
    const std::filesystem::path manifestPath = root / L".dead-air-x64" / L"update-cache" / utf8_to_wide(version) /
        L"content-manifest.txt";
    std::string error;
    if (!download_manifest(stop, manifestAsset, manifestPath, error))
    {
        Msg("* Update: the content of %s could not be measured: %s", version.c_str(), error.c_str());
        return 0;
    }

    ContentManifest::Manifest manifest;
    std::string parseError;
    const bool parsed = ContentManifest::ParseFile(manifestPath.wstring(), manifest, parseError) &&
        manifest.ContentIdMatches();
    std::error_code removeError;
    std::filesystem::remove(manifestPath, removeError);
    if (!parsed)
        return 0;

    ContentResolver::Options options;
    options.verifyHashes = false;
    options.cancel = stop;
    ContentResolver::Plan plan;
    std::string resolveError;
    if (!ContentResolver::Resolve(manifest, paths, options, plan, resolveError) || plan.Complete())
        return 0;

    ContentDownload::Options download;
    download.repo = AssetsRepository;
    download.qaBaseUrl = ContentDownload::QaBaseUrl();
    download.cancel = stop;
    const u64 bytes = ContentDownload::Estimate(plan, paths, download);
    Msg("* Update: the content of %s adds %llu byte(s) in %zu bundle(s)", version.c_str(),
        static_cast<unsigned long long>(bytes), plan.jobs.size());
    return bytes;
}

// Puts the incoming version's content into the cache before the update is armed.
//
// Only into the CACHE. Installing it here would mean moving files the running game has mapped,
// which fails, and demoting the bundles it is currently reading, which it would not survive.
// The updater does the rename after this process has exited - that is what the appended
// --content-commit is for - so by the time the player is back in the game the content is in
// place and the second wait is a rename rather than another download.
//
// Failure is not fatal to the update. The worst case is the installation the player would have
// had anyway: it comes up incomplete and offers to repair.
void prefetch_content(const std::stop_token& stop, const std::filesystem::path& root, const ReleaseAsset& manifestAsset,
    const std::string& version, u64 progressBase)
{
    if (manifestAsset.url.empty())
    {
        Msg("* Update: the release publishes no content manifest, content will be fetched after the restart");
        return;
    }

    ContentPaths::Layout paths;
    paths.root = root;

    std::error_code createError;
    std::filesystem::create_directories(paths.Cache(), createError);
    const std::filesystem::path pending = paths.Cache() / L"pending-manifest.txt";

    std::string error;
    if (!download_manifest(stop, manifestAsset, pending, error))
    {
        Msg("! Update: could not fetch the target content manifest: %s", error.c_str());
        return;
    }

    ContentManifest::Manifest manifest;
    std::string parseError;
    if (!ContentManifest::ParseFile(pending.wstring(), manifest, parseError) ||
        !manifest.ContentIdMatches())
    {
        Msg("! Update: the target content manifest is not usable: %s",
            parseError.empty() ? "its content-id does not match its bundles" : parseError.c_str());
        std::filesystem::remove(pending, createError);
        return;
    }

    ContentResolver::Options options;
    options.verifyHashes = false; // the bundles on disk were verified at startup
    ContentResolver::Plan plan;
    std::string resolveError;
    if (!ContentResolver::Resolve(manifest, paths, options, plan, resolveError))
    {
        Msg("! Update: could not plan the content for %s: %s", version.c_str(), resolveError.c_str());
        return;
    }
    if (plan.Complete())
    {
        Msg("* Update: the installed content already satisfies %s", version.c_str());
        return;
    }

    // Marked before the first byte lands. Nothing here mutates database\, but the cache now
    // holds bytes for a version that is not installed, and a crash between here and the commit
    // must not read as a healthy installation.
    ContentState::WriteLatch(paths.Latch(), manifest.version, ContentState::Reason::UpdateCommit);

    Msg("* Update: fetching %llu byte(s) of content for %s",
        static_cast<unsigned long long>(plan.bytesToFetch), version.c_str());

    ContentDownload::Options download;
    download.repo = AssetsRepository;
    download.qaBaseUrl = ContentDownload::QaBaseUrl();
    download.cancel = stop;
    download.onLog = [](const std::string& line) { Msg("* [content] %s", line.c_str()); };
    // The same bar as the update: the player waits for both, so both fill it.
    download.onProgress = [progressBase](const ContentDownload::Progress& progress)
    {
        if (progress.planning)
            return;
        // The total first: a window reading between the two stores must not see more done than due.
        service().totalBytes.store(progressBase + std::max(progress.total, progress.done), std::memory_order_release);
        service().downloadedBytes.store(progressBase + progress.done, std::memory_order_release);
    };

    const ContentDownload::Result result = ContentDownload::Fetch(plan, paths, download);
    if (!result.ok)
    {
        // The update still goes ahead. Whatever arrived stays in the cache, so the repair the
        // player is offered after the restart resumes rather than starting over.
        Msg("! Update: content could not be fetched now (%s) - the game will offer to repair",
            result.error.c_str());
        return;
    }
    Msg("* Update: content for %s is staged and will be installed with the update", version.c_str());
}

void download_worker(const std::stop_token& stop)
{
    ServiceState& instance = service();
    std::string version;
    std::string digest;
    std::string name;
    ReleaseAsset contentManifest;
    u64 contentBytes{};
    {
        std::lock_guard lock(instance.dataMutex);
        version = instance.version;
        digest = instance.fullDigest;
        name = instance.fullName;
        contentManifest = instance.contentManifest;
        contentBytes = instance.contentBytes;
    }

    const std::filesystem::path root = game_directory();
    if (root.empty() || !instance.engine)
    {
        set_state(UpdateService::State::DownloadFailed, "Could not determine the game directory");
        return;
    }
    EngineUpdate& engine = *instance.engine;
    const auto failed = [](const std::string& reason)
    {
        Msg("! Update download failed: %s", reason.c_str());
        set_state(UpdateService::State::DownloadFailed, reason);
    };

    // What an interrupted download had fetched is here, so a retry has less to do.
    const bool delta = instance.payload.load(std::memory_order_acquire) == UpdateService::Payload::Delta;
    instance.totalBytes.store((delta ? engine.DownloadBytes() : engine.WholeBytes()) + contentBytes, std::memory_order_release);

    const std::filesystem::path cache = update_cache(root) / utf8_to_wide(version);
    std::filesystem::path archive = cache / utf8_to_wide(UpdateAssetPrefix + version + DeltaArchiveSuffix);
    std::string reason;
    std::string built;
    const EngineUpdate::Result result = delta ?
        engine.Build(DeadAirRefined::Version, archive, built, {instance.downloadedBytes, instance.totalBytes}, stop, reason) :
        EngineUpdate::Result::Failed;
    if (result == EngineUpdate::Result::Interrupted)
    {
        failed(reason);
        return;
    }
    if (result == EngineUpdate::Result::Done)
    {
        digest = "sha256:" + built;
        Msg("* Update delta written: %zu file(s), %llu byte(s) fetched", engine.Differing(),
            static_cast<unsigned long long>(instance.downloadedBytes.load(std::memory_order_acquire)));
    }
    else
    {
        // The whole archive is always the answer: same files, its own digest.
        if (delta)
        {
            Msg("! Update delta failed (%s) - fetching the whole archive", reason.c_str());
            instance.payload.store(UpdateService::Payload::Full, std::memory_order_release);
            instance.downloadedBytes.store(0, std::memory_order_release);
            instance.totalBytes.store(engine.WholeBytes() + contentBytes, std::memory_order_release);
        }
        archive = cache / utf8_to_wide(name);
        if (!engine.FetchWhole(archive, instance.downloadedBytes, stop, reason))
        {
            failed(reason);
            return;
        }
    }

    // The payload is in hand; now the content it will want. Done before the update is offered
    // as ready so the player takes one restart, not a restart and then a download.
    prefetch_content(stop, root, contentManifest, version,
        instance.downloadedBytes.load(std::memory_order_acquire));

    {
        std::lock_guard lock(instance.dataMutex);
        instance.archivePath = archive;
        instance.digest = digest;
        instance.message.clear();
    }
    // Whatever the estimate said, the bar ends full.
    instance.totalBytes.store(instance.downloadedBytes.load(std::memory_order_acquire), std::memory_order_release);
    Msg("* Update download ready: %s", version.c_str());
    instance.state.store(UpdateService::State::Ready, std::memory_order_release);
}

// What nobody expected is a failed update, not the end of the process.
void run_worker(std::stop_token stop, void (*work)(const std::stop_token&), UpdateService::State failed)
{
    try
    {
        work(stop);
    }
    catch (const std::exception& error)
    {
        Msg("! Update: %s", error.what());
        set_state(failed, error.what());
    }
}

std::wstring quote_argument(std::wstring_view value)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (const wchar_t character : value)
    {
        if (character == L'\\')
        {
            ++slashes;
            continue;
        }
        if (character == L'\"')
        {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(L'\"');
            slashes = 0;
            continue;
        }
        result.append(slashes, L'\\');
        slashes = 0;
        result.push_back(character);
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'\"');
    return result;
}

bool write_restart_command(const std::filesystem::path& path)
{
    const wchar_t* commandLine = GetCommandLineW();
    if (!commandLine || !*commandLine)
        return false;
    const size_t bytes = (wcslen(commandLine) + 1) * sizeof(wchar_t);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool result = bytes <= std::numeric_limits<DWORD>::max() &&
        WriteFile(file, commandLine, static_cast<DWORD>(bytes), &written, nullptr) &&
        written == static_cast<DWORD>(bytes);
    FlushFileBuffers(file);
    CloseHandle(file);
    return result;
}
}

bool UpdateService::MajorNoticeEnabled() { return g_dar_major_update_notice != 0; }

void UpdateService::SetMajorNoticeEnabled(bool enabled) { g_dar_major_update_notice = enabled ? 1 : 0; }

void UpdateService::StartCheck()
{
    // A mod that changed the installation owns it: an update would overwrite its files
    // with our payload, so the check does not even start.
    if (ModOptOut::AutoUpdateDisabled())
    {
        static bool reported = false;
        if (!reported)
        {
            reported = true;
            Msg("* Update check skipped: disabled by mods");
        }
        return;
    }

    // An update rewrites the installation, which a run on another fs config only reads: the
    // installation is updated when it is started on its own.
    if (FS.fs_config_elsewhere())
    {
        static bool reported = false;
        if (!reported)
        {
            reported = true;
            Msg("* Update check skipped: the game runs on another fs config");
        }
        return;
    }

    ServiceState& instance = service();
    if (instance.started.exchange(true, std::memory_order_acq_rel))
        return;
    instance.state.store(State::Checking, std::memory_order_release);
    instance.worker = std::jthread(run_worker, check_worker, UpdateService::State::CheckFailed);
}

bool UpdateService::StartDownload()
{
    ServiceState& instance = service();
    const State current = instance.state.load(std::memory_order_acquire);
    if (current != State::Available && current != State::DownloadFailed)
        return false;
    // The check thread may still be measuring the content; the download measures it again anyway.
    instance.worker = {};

    instance.downloadedBytes.store(0, std::memory_order_release);
    {
        std::lock_guard lock(instance.dataMutex);
        instance.message.clear();
    }
    instance.state.store(State::Downloading, std::memory_order_release);
    Msg("* Update download started");
    instance.worker = std::jthread(run_worker, download_worker, UpdateService::State::DownloadFailed);
    return true;
}

bool UpdateService::RestartAndApply()
{
    ServiceState& instance = service();
    const State current = instance.state.load(std::memory_order_acquire);
    if ((current != State::Ready && current != State::ApplyFailed) || instance.applying.exchange(true))
        return false;
    instance.worker = {};

    std::string version;
    std::string digest;
    std::filesystem::path archive;
    {
        std::lock_guard lock(instance.dataMutex);
        version = instance.version;
        digest = instance.digest;
        archive = instance.archivePath;
    }

    const std::filesystem::path root = game_directory();
    const std::filesystem::path installedUpdater = root / L"DeadAirUpdater.exe";
    const std::filesystem::path cache = archive.parent_path();
    const std::filesystem::path temporaryUpdater = cache / L"ApplyUpdate.exe";
    const std::filesystem::path restartCommand = cache / L"restart-command.bin";
    if (root.empty() || !CopyFileW(installedUpdater.c_str(), temporaryUpdater.c_str(), FALSE) ||
        !write_restart_command(restartCommand))
    {
        Msg("! Update process preparation failed");
        set_state(State::ApplyFailed, "Could not prepare the update process");
        instance.applying.store(false);
        return false;
    }

    std::wstring commandLine = quote_argument(temporaryUpdater.wstring());
    commandLine.append(L" --game-dir ").append(quote_argument(root.wstring()));
    commandLine.append(L" --archive ").append(quote_argument(archive.wstring()));
    commandLine.append(L" --version ").append(quote_argument(utf8_to_wide(version)));
    commandLine.append(L" --digest ").append(quote_argument(utf8_to_wide(digest)));
    commandLine.append(L" --wait-pid ").append(std::to_wstring(GetCurrentProcessId()));
    commandLine.append(L" --restart-command ").append(quote_argument(restartCommand.wstring()));
    // Appended, never depended on. The launched 1.4.x commits content itself when it starts, so
    // this is only the belt to that braces - and an updater from before the content system
    // simply never reads the token, which is exactly what lets an installed 1.3.5 apply the
    // 1.4.0 payload without knowing content exists.
    commandLine.append(L" --content-commit");

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(temporaryUpdater.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, root.c_str(), &startup, &process))
    {
        Msg("! Update process launch failed: Windows error %u", GetLastError());
        set_state(State::ApplyFailed, "Could not start the update process");
        instance.applying.store(false);
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    Engine.Event.Defer("KERNEL:quit");
    return true;
}

void UpdateService::Dismiss()
{
    ServiceState& instance = service();
    const State current = instance.state.load(std::memory_order_acquire);
    if (current == State::Available || current == State::DownloadFailed || current == State::ApplyFailed)
        instance.state.store(State::Dismissed, std::memory_order_release);
}

void UpdateService::DismissMajor() { service().majorDismissed.store(true, std::memory_order_release); }

void UpdateService::OpenMajorReleasePage()
{
    std::string url;
    {
        std::lock_guard lock(service().dataMutex);
        url = service().majorUrl;
    }
    // Only ever a GitHub release page, straight from the API response we already trust.
    if (url.starts_with("https://github.com/"))
        ShellExecuteW(nullptr, L"open", utf8_to_wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

UpdateService::Snapshot UpdateService::GetSnapshot()
{
    ServiceState& instance = service();
    Snapshot snapshot;
    snapshot.state = instance.state.load(std::memory_order_acquire);
    snapshot.downloadedBytes = instance.downloadedBytes.load(std::memory_order_acquire);
    snapshot.totalBytes = instance.totalBytes.load(std::memory_order_acquire);
    snapshot.payload = instance.payload.load(std::memory_order_acquire);
    snapshot.majorDismissed = instance.majorDismissed.load(std::memory_order_acquire);
    {
        std::lock_guard lock(instance.dataMutex);
        snapshot.version = instance.version;
        snapshot.message = instance.message;
        snapshot.themeEn = instance.themeEn;
        snapshot.themeRu = instance.themeRu;
        snapshot.changesEn = instance.changesEn;
        snapshot.changesRu = instance.changesRu;
        snapshot.majorVersion = instance.majorVersion;
        snapshot.majorUrl = instance.majorUrl;
        snapshot.majorThemeEn = instance.majorThemeEn;
        snapshot.majorThemeRu = instance.majorThemeRu;
        snapshot.majorChangesEn = instance.majorChangesEn;
        snapshot.majorChangesRu = instance.majorChangesRu;
    }
    return snapshot;
}

void UpdateService::Shutdown()
{
    service().worker = {};
}
