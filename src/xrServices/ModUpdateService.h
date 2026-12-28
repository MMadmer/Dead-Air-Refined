// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Update checks and downloads for XMS modules, behind the Mods menu.
// Contract: docs/dead-air/MOD_UPDATES.md, section 3.

namespace ModUpdateService
{
enum class State : u8
{
    NoSource,    // the manifest names no [update] github
    Unchecked,
    Checking,
    Current,
    NoRelease,   // the repository publishes no descriptor for this module
    Available,
    Blocked,     // the release needs a newer game
    Refused,     // a catalog module's release breaks the catalog's rules (MOD_CATALOG 1)
    CheckFailed,
    Queued,
    Preparing,   // hashing installed files to find what the release already has here
    Downloading,
    Staged,      // swapped in by the next start
    Failed
};

// Why an update or an installation goes no further. The technical reason goes to the log; the player is told what to do.
enum class Failure : u8
{
    None,
    Network,   // the connection brings nothing
    Server,    // the server answers, and not with the release
    Space,
    Disk,      // the game's folder takes no files
    Damaged,   // the release is not what its descriptor says
    Rules,     // the catalog does not take the release: it breaks a rule or is revoked
    Unlisted,  // the catalog does not offer the module
    Moved,     // the catalog names another repository for it
    Flagged,   // by VirusTotal
    Present,   // installed already, or on its way
    Taken,     // another module has its id
    Unexpected
};
// The string that tells the player what to do about it.
pcstr Advice(Failure failure);

struct ModuleStatus
{
    xr_string id;
    State state{State::NoSource};
    // Available, Blocked, and every state of an update in flight
    xr_string version;
    // The release carries the version that is already installed, with other content: the author
    // took it down and published it again. The same update, told to the player in other words -
    // "1.0.0 is available" over an installed 1.0.0 reads like a fault.
    bool reissue{};
    // The game version a release asks for when this game is older: Blocked, or Available when
    // the player takes releases made for other game versions (AnyGameVersion). Empty for a
    // descriptor schema this build cannot read, which no version number on our side can express.
    xr_string requiresGame;
    // behind CheckFailed, Refused and Failed: for the player, and in words for the log
    Failure failure{Failure::None};
    xr_string message;
    // installed by hand, and its files are not a release the Mod Browser stands behind
    // (MOD_CATALOG 14.1): a local, modified copy
    bool handModified{};
    // one of the game's official modules, byte for byte a release the signed list names (MOD_UPDATES 4.1)
    bool official{};
    // Available: what the update is expected to download. Preparing: bytes of installed files
    // hashed. Downloading: packed bytes fetched.
    u64 downloadedBytes{};
    u64 totalBytes{};

    bool operator==(const ModuleStatus&) const = default;
};

struct Snapshot
{
    // one entry per XMS::Modules() entry, same order
    xr_vector<ModuleStatus> modules;
    // installations from the Mod Browser, oldest first (MOD_CATALOG 14)
    xr_vector<ModuleStatus> installs;
    bool busy{};
    // the queue ran dry with at least one module staged and the player has not been asked yet
    bool restartPrompt{};
};

// The player's word (Mods > Other game versions, `mods_any_game_version`, off by default): a
// release that asks for a newer game than this one is installed and updated all the same - it
// may not work, and the Mods menu says so. A descriptor schema this build cannot read stays out:
// nothing of it can be read. Setting it checks again; the player's settings are the caller's to save.
bool AnyGameVersion();
void SetAnyGameVersion(bool on);
// The modules whose release was judged by the game version it asks for are checked again.
void RecheckGameVersions();

// Once per process from the main menu, and again from the Mods window: a pass only touches
// modules that were never checked or whose last check failed.
void StartCheck();
// A catalog was accepted: modules installed by hand are held against it again (MOD_CATALOG 14.1).
// Any thread.
void CatalogRefreshed();

bool StartUpdate(pcstr moduleId);
// Number of modules queued.
u32 StartUpdateAll();

// The console's way in (xms_update): checks first, then takes what turned out to be available.
// An empty id means every module. Unlike the buttons it needs no finished check to act on.
void RequestUpdate(pcstr moduleId);
// One log line per module (xms_update_status).
void LogStatus();

// Cheap enough for every frame: the main menu reopens the Mods window for a prompt that came
// due after the player had left it.
bool RestartPromptPending();
void AcknowledgeRestartPrompt();
// Starts a fresh copy of the game, which waits for this one to end. True when it was started: the caller quits the game.
bool RestartGame();

// Opens the module's page. The URL was validated when the manifest was read and is validated
// again here: the check is the whole point of the feature, so it sits next to the launch.
bool OpenWebsite(pcstr moduleId);

// Installs a module the mod catalog lists: its live release, held to the catalog's rules, is
// staged and moved in by the next start (MOD_CATALOG 14). Failure::None when it is on its way.
Failure StartInstall(pcstr moduleId);
// Of an update or an installation that waits or is under way: the module is as it was before it was asked for.
void StopDownload(pcstr moduleId);
// Takes a module away at the next start; Cancel takes the request back.
bool StageRemoval(pcstr moduleId, xr_string& error);
void CancelRemoval(pcstr moduleId);

// The disclaimer of the author of the game (MOD_CATALOG 14), for what the console starts.
void LogDisclaimer();

Snapshot GetSnapshot();
void Shutdown();
}
