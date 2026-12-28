// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "UpdateService.h"
#include "GameClient.h"
#include "ModOptOut.h"
#include "Platform/Update.h"
#include "UpdaterProgram.h"

#include "xrCore/Platform/Program.h"
#include "xrCore/ProductVersion.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Threading/OwnThread.h"

#include "xrContentSync/AssetClient.h"
#include "xrContentSync/ContentDownload.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/ContentResolver.h"
#include "xrContentSync/ContentState.h"
#include "xrContentSync/EngineUpdate.h"
#include "xrNet/Hash.h"
#include "xrNet/Json.h"
#include "xrNet/Text.h"
#include "xrCore/Platform/System.h"

// Console-backed user switch for the MAJOR-release notice only, registered as
// `dar_major_update_notice` (console_commands.cpp) so the options system persists it like any
// other setting. Ordinary updates are never gated on it.
int g_dar_major_update_notice = 1;

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
constexpr std::string_view ReleasesUrl =
    "https://api.github.com/repos/MMadmer/Dead-Air-Refined/releases?per_page=30";
constexpr pcstr UpdateAssetPrefix = "Dead-Air-Refined-";
// What the client writes the delta into, next to where a downloaded archive would land.
constexpr pcstr DeltaArchiveSuffix = "-Update_Delta.zip";
// A delta that would fetch most of the archive anyway is not worth its extra requests.
constexpr double DeltaWorthRatio = 0.9;
// The target version's content manifest, published alongside the installers. It is the one
// asset a client reads before deciding anything, which is why it cannot live only inside a
// payload the client has not applied yet.
constexpr pcstr ContentManifestAssetSuffix = "-content-manifest.txt";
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

struct Task
{
    void (*work)(const std::stop_token&){};
    UpdateService::State working{};
    UpdateService::State failed{}; // when nobody expected the end of it
};

struct ServiceState
{
    std::atomic<UpdateService::State> state{UpdateService::State::Idle};
    std::atomic<u64> downloadedBytes{};
    std::atomic<u64> totalBytes{};
    // Set by a download the disk has no room for.
    std::atomic<u64> spaceRequired{};
    std::atomic<u64> spaceFree{};
    std::atomic_bool started{};
    std::atomic_bool majorDismissed{};
    // The updater is on its way and the game is quitting: a second click must not try to copy
    // over an updater that is already running and report the update as failed.
    std::atomic_bool applying{};
    std::atomic<UpdateService::Payload> payload{UpdateService::Payload::Full};

    std::mutex mutex; // of the texts and of what the worker has to do
    std::shared_ptr<const UpdateService::Texts> texts = std::make_shared<UpdateService::Texts>();
    std::optional<Task> next;
    std::stop_source stop; // of the task in progress
    bool working{};

    // The worker's alone: what a task leaves for the one after it.
    std::unique_ptr<EngineUpdate> engine; // the release offered
    ReleaseAsset contentManifest;
    std::string fullDigest;
    std::string fullName;
    u64 contentBytes{}; // what the content of its version adds to the update itself

    // The archive to apply: written before the state is Ready.
    std::string digest;
    std::filesystem::path archivePath;

    Threading::OwnThread worker;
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

// QA only: a stand-in for the release list on this computer.
std::string qa_api_url()
{
    if (!Core.Params || !strstr(Core.Params, "-qa_update"))
        return {};
    const std::string url = Platform::variable("DAR_QA_UPDATE_API");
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
        const std::string_view line = Net::Trim(body.substr(0, end));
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
        const std::string_view line = Net::Trim(body.substr(0, end));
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
        const std::string_view item = Net::Trim(line.substr(2));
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

// The hash of a digest as GitHub writes it, "sha256:<hex>", in the case Net::Hex writes.
std::string sha256_of(const std::string& digest)
{
    return digest.empty() ? digest : Net::Lowered(std::string_view(digest).substr(xr_strlen("sha256:")));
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

// The version of the files the programs of both systems share.
std::string installed_version(const std::filesystem::path& root)
{
    std::ifstream input(root / L".dead-air-x64" / L"port-version.txt", std::ios::binary);
    std::string line;
    std::getline(input, line);
    return std::string(Net::Trim(line));
}

// The version whose patch the applier refused: what it did not receive was not what the
// installation held. The full archive is the answer then.
std::string patch_rejected_version()
{
    const std::filesystem::path marker = Platform::program_folder() / L".dead-air-x64" / L"patch-rejected.txt";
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
        const ReleaseAsset* full = find_asset(release, Platform::kUpdateArchive);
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
    if (const ReleaseAsset* pack = find_asset(*selectedRelease, Platform::kUpdatePack))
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

// Another set of texts in the place of the one there is, which whoever reads it keeps.
template <typename Change>
void change_texts(Change&& change)
{
    ServiceState& instance = service();
    std::lock_guard lock(instance.mutex);
    auto texts = std::make_shared<UpdateService::Texts>(*instance.texts);
    change(*texts);
    instance.texts = std::move(texts);
}

std::shared_ptr<const UpdateService::Texts> current_texts()
{
    ServiceState& instance = service();
    std::lock_guard lock(instance.mutex);
    return instance.texts;
}

// Only ever a page of GitHub, straight from the answer that is trusted already.
void open_release_page(const xr_string& address)
{
    if (address.starts_with("https://github.com/"))
        Platform::open_address(address);
}

void set_state(UpdateService::State state, std::string_view message = {})
{
    change_texts([&](UpdateService::Texts& texts) { texts.message = message; });
    service().state.store(state, std::memory_order_release);
}

// How a task ends. One that was stopped says nothing: who stopped it has said it.
void finish_task(const std::stop_token& stop, UpdateService::State state, std::string_view message = {})
{
    change_texts([&](UpdateService::Texts& texts) { texts.message = message; });
    std::lock_guard lock(service().mutex);
    if (!stop.stop_requested())
        service().state.store(state, std::memory_order_release);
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
    const std::filesystem::path kept = offered;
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
        set_state(UpdateService::State::CheckFailed, error);
        return;
    }

    const auto current = parse_version(DeadAirRefined::Version);
    if (!current)
    {
        error = "The installed version is not valid SemVer";
        Msg("! Update check skipped: %s", error.c_str());
        set_state(UpdateService::State::CheckFailed, error);
        return;
    }

    ServiceState& instance = service();

    // The major notice is decided on its own and survives a "no update" verdict: the two
    // answers are independent.
    if (const Release* major = select_major(releases, *current))
    {
        change_texts([&](UpdateService::Texts& texts)
        {
            texts.majorVersion = major->tag;
            texts.majorUrl = major->url;
            texts.majorThemeEn = extract_release_theme(major->body, "## EN", "## Theme");
            texts.majorThemeRu = Utf8ToPage(extract_release_theme(major->body, "## RU", "## Тема"));
            texts.majorChangesEn = extract_release_changes(major->body, "## EN", "## Changes", "## Theme");
            texts.majorChangesRu = Utf8ToPage(
                extract_release_changes(major->body, "## RU", "## Изменения", "## Тема"));
        });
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
        sweep_update_cache(Platform::program_folder(), {});
        Msg("* Update check completed: version %s is current", DeadAirRefined::Version);
        set_state(UpdateService::State::Current);
        return;
    }

    const UpdateChoice& choice = *update;
    change_texts([&](UpdateService::Texts& texts)
    {
        const std::string& body = choice.release.body;
        texts.version = choice.release.tag;
        texts.themeEn = extract_release_theme(body, "## EN", "## Theme");
        texts.themeRu = Utf8ToPage(extract_release_theme(body, "## RU", "## Тема"));
        texts.changesEn = extract_release_changes(body, "## EN", "## Changes", "## Theme");
        texts.changesRu = Utf8ToPage(extract_release_changes(body, "## RU", "## Изменения", "## Тема"));
        texts.message.clear();
    });

    const std::filesystem::path root = Platform::program_folder();
    if (std::error_code none; Platform::kOtherUpdater && std::filesystem::exists(root / Platform::kOtherUpdater, none) &&
        installed_version(root) != choice.release.tag)
    {
        Msg("* Update %s waits: the game for the other system in this folder is updated first", choice.release.tag.c_str());
        set_state(UpdateService::State::Current);
        return;
    }
    auto payload = UpdateService::Payload::Full;
    sweep_update_cache(root, choice.release.tag);
    instance.engine = std::make_unique<EngineUpdate>(engine_release(choice), root, update_cache(root) / choice.release.tag);
    EngineUpdate& engine = *instance.engine;
    u64 payloadBytes = engine.WholeBytes();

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

    instance.contentManifest = choice.contentManifest;
    instance.fullDigest = choice.full.digest;
    instance.fullName = choice.full.name;
    instance.contentBytes = 0;
    instance.payload.store(payload, std::memory_order_release);
    instance.totalBytes.store(payloadBytes, std::memory_order_release);
    instance.downloadedBytes.store(0, std::memory_order_release);
    Msg("* Update available: %s -> %s, %s, %llu byte(s) of update", DeadAirRefined::Version, choice.release.tag.c_str(),
        payload == UpdateService::Payload::Delta ? "delta of the full archive" : choice.full.name.c_str(),
        static_cast<unsigned long long>(payloadBytes));
    const std::shared_ptr<const UpdateService::Texts> texts = current_texts();
    Msg("* Update changelog: EN %zu bytes, RU %zu bytes", texts->changesEn.size(), texts->changesRu.size());
    instance.state.store(UpdateService::State::Available, std::memory_order_release);

    // The content the new version adds is measured after the offer is up, not before it: on a
    // release that changed a large bundle that reads the revision on disk, which takes seconds.
    // The window shows the size grow when it is known; taking the offer first stops it.
    const u64 contentBytes = estimate_content(stop, root, choice.contentManifest, choice.release.tag);
    if (contentBytes && !stop.stop_requested())
    {
        instance.contentBytes = contentBytes;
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
    const std::filesystem::path manifestPath = root / L".dead-air-x64" / L"update-cache" / version / L"content-manifest.txt";
    std::string error;
    if (!download_manifest(stop, manifestAsset, manifestPath, error))
    {
        Msg("* Update: the content of %s could not be measured: %s", version.c_str(), error.c_str());
        return 0;
    }

    ContentManifest::Manifest manifest;
    std::string parseError;
    const bool parsed = ContentManifest::ParseFile(manifestPath, manifest, parseError) &&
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
    download.repo = ContentDownload::AssetsRepository;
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
    const std::filesystem::path pending = paths.PendingManifest();

    std::string error;
    if (!download_manifest(stop, manifestAsset, pending, error))
    {
        Msg("! Update: could not fetch the target content manifest: %s", error.c_str());
        return;
    }

    ContentManifest::Manifest manifest;
    std::string parseError;
    if (!ContentManifest::ParseFile(pending, manifest, parseError) ||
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

    // The room is the update's first: what the content lacks the game asks for after the restart.
    const u64 required = ContentResolver::RequiredFreeBytes(plan);
    if (const u64 free = ContentResolver::FreeBytes(root); free && free < required)
    {
        Msg("! Update: the content of %s needs %llu byte(s) of the disk and %llu are free - it will be fetched after the restart",
            version.c_str(), static_cast<unsigned long long>(required), static_cast<unsigned long long>(free));
        return;
    }

    // Marked before the first byte lands. Nothing here mutates database\, but the cache now
    // holds bytes for a version that is not installed, and a crash between here and the commit
    // must not read as a healthy installation.
    const bool marked = ContentState::LatchPresent(paths.Latch());
    ContentState::WriteLatch(paths.Latch(), manifest.version, ContentState::Reason::UpdateCommit);

    Msg("* Update: fetching %llu byte(s) of content for %s",
        static_cast<unsigned long long>(plan.bytesToFetch), version.c_str());

    ContentDownload::Options download;
    download.repo = ContentDownload::AssetsRepository;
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
    if (stop.stop_requested())
    {
        // No update follows: the installation is what it was. The bytes stay for the next time.
        if (!marked)
            ContentState::ClearLatch(paths.Latch());
        return;
    }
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
    const std::filesystem::path root = Platform::program_folder();
    const std::string version(current_texts()->version);
    const u64 contentBytes = instance.contentBytes;
    EngineUpdate& engine = *instance.engine;
    const auto failed = [&stop](const std::string& reason)
    {
        if (!stop.stop_requested())
            Msg("! Update download failed: %s", reason.c_str());
        finish_task(stop, UpdateService::State::DownloadFailed, reason);
    };
    // Asked before the first byte: a disk that is full half way costs the player the whole wait.
    const auto fits = [&](const u64 required)
    {
        const u64 free = ContentResolver::FreeBytes(root);
        if (!free || free >= required)
            return true;
        instance.spaceFree.store(free, std::memory_order_relaxed);
        instance.spaceRequired.store(required, std::memory_order_relaxed);
        failed("not enough disk space: " + std::to_string(required) + " bytes needed, " + std::to_string(free) + " available");
        return false;
    };

    // What an interrupted download had fetched is here, so a retry has less to do.
    const bool delta = instance.payload.load(std::memory_order_acquire) == UpdateService::Payload::Delta;
    instance.downloadedBytes.store(0, std::memory_order_release);
    instance.totalBytes.store((delta ? engine.DownloadBytes() : engine.WholeBytes()) + contentBytes, std::memory_order_release);

    if (delta && !fits(engine.SpaceNeeded()))
        return;

    const std::filesystem::path cache = update_cache(root) / version;
    std::filesystem::path archive = cache / (UpdateAssetPrefix + version + DeltaArchiveSuffix);
    std::string digest = instance.fullDigest;
    std::string reason;
    std::string built;
    const EngineUpdate::Result result = delta ?
        engine.Build(DeadAirRefined::Version, archive, built, {instance.downloadedBytes, instance.totalBytes}, stop, reason) :
        EngineUpdate::Result::Failed;
    if (result == EngineUpdate::Result::Interrupted || stop.stop_requested())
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
        if (!fits(engine.WholeSpaceNeeded()))
            return;
        archive = cache / instance.fullName;
        if (!engine.FetchWhole(archive, instance.downloadedBytes, stop, reason))
        {
            failed(reason);
            return;
        }
    }

    // The payload is in hand; now the content it will want. Done before the update is offered
    // as ready so the player takes one restart, not a restart and then a download.
    prefetch_content(stop, root, instance.contentManifest, version,
        instance.downloadedBytes.load(std::memory_order_acquire));
    if (stop.stop_requested())
        return;

    instance.archivePath = archive;
    instance.digest = digest;
    // Whatever the estimate said, the bar ends full.
    instance.totalBytes.store(instance.downloadedBytes.load(std::memory_order_acquire), std::memory_order_release);
    Msg("* Update download ready: %s", version.c_str());
    finish_task(stop, UpdateService::State::Ready);
}

// One task after another, until there is none.
void run_tasks()
{
    ServiceState& instance = service();
    for (;;)
    {
        Task task;
        std::stop_token stop;
        {
            std::lock_guard lock(instance.mutex);
            instance.working = instance.next.has_value();
            if (!instance.working)
                return;
            task = *instance.next;
            instance.next.reset();
            instance.stop = std::stop_source();
            stop = instance.stop.get_token();
            instance.state.store(task.working, std::memory_order_release);
        }
        try
        {
            task.work(stop);
        }
        catch (const std::exception& error)
        {
            // A failed update, not the end of the process.
            Msg("! Update: %s", error.what());
            finish_task(stop, task.failed, error.what());
        }
    }
}

// The task in progress is stopped, and this one follows it. Nobody waits for that.
void start_task(const Task& task)
{
    ServiceState& instance = service();
    std::lock_guard lock(instance.mutex);
    instance.next = task;
    instance.stop.request_stop();
    // (A thread that said it works no longer has left or is leaving.)
    if (!std::exchange(instance.working, true))
        instance.worker = Threading::OwnThread("Updates", &run_tasks);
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
    start_task({check_worker, State::Checking, State::CheckFailed});
}

bool UpdateService::StartDownload()
{
    ServiceState& instance = service();
    const State current = instance.state.load(std::memory_order_acquire);
    if (current != State::Available && current != State::DownloadFailed)
        return false;
    instance.downloadedBytes.store(0, std::memory_order_release);
    instance.spaceRequired.store(0, std::memory_order_relaxed);
    set_state(State::Downloading);
    Msg("* Update download started");
    // (The check may still be measuring the content; the download measures it again anyway.)
    start_task({download_worker, State::Downloading, State::DownloadFailed});
    return true;
}

void UpdateService::StopDownload()
{
    ServiceState& instance = service();
    std::lock_guard lock(instance.mutex);
    if (instance.state.load(std::memory_order_acquire) != State::Downloading)
        return;
    instance.next.reset();
    instance.stop.request_stop();
    instance.state.store(State::Available, std::memory_order_release);
    Msg("* Update download stopped");
}

bool UpdateService::RestartAndApply()
{
    ServiceState& instance = service();
    const State current = instance.state.load(std::memory_order_acquire);
    if ((current != State::Ready && current != State::ApplyFailed) || instance.applying.exchange(true))
        return false;

    // --content-commit is appended, never depended on. The launched game commits content itself when
    // it starts, so this is only the belt to that braces - and an updater from before the content
    // system simply never reads the token, which is exactly what lets an installed 1.3.5 apply the
    // 1.4.0 payload without knowing content exists.
    const UpdaterProgram::Start started = UpdaterProgram::Launch(Platform::program_folder(), instance.archivePath.parent_path(),
        {"--archive", instance.archivePath, "--version", std::string(current_texts()->version), "--digest", instance.digest,
            "--content-commit"});
    if (started == UpdaterProgram::Start::Done)
        return true;
    const pcstr reason = started == UpdaterProgram::Start::Taken ? "another update of this installation is under way" :
                                                                  "the update process could not be started";
    Msg("! Update: %s", reason);
    set_state(State::ApplyFailed, reason);
    instance.applying.store(false);
    return false;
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
    open_release_page(current_texts()->majorUrl);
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
    snapshot.spaceRequired = instance.spaceRequired.load(std::memory_order_relaxed);
    snapshot.spaceFree = instance.spaceFree.load(std::memory_order_relaxed);
    snapshot.texts = current_texts();
    return snapshot;
}

void UpdateService::Shutdown()
{
    ServiceState& instance = service();
    {
        std::lock_guard lock(instance.mutex);
        instance.next.reset();
        instance.stop.request_stop();
    }
    instance.worker = {};
}
