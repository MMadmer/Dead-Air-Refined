// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <memory>

namespace UpdateService
{
enum class State : u8
{
    Idle,
    Checking,
    Current,
    Available,
    Downloading,
    Ready,
    Dismissed,
    CheckFailed,
    DownloadFailed,
    ApplyFailed
};

// What the offer is going to pull. A delta is the files of the full archive this installation
// does not hold, made the cheapest way whatever version it is on (EngineUpdate.h). The applier
// takes the rest from the installation.
enum class Payload : u8
{
    Full,
    Delta
};

// What a release says of itself in one language, in UTF-8.
struct Notes
{
    xr_string language; // the code of the heading of its block, in small letters: en
    xr_string theme;    // the headline over the list of the changes; empty: the notes carry no theme section
    xr_string changes;
};

// What a release says of itself. A set of texts is never changed: the service puts another one in its place, and a window reads
// the one it was given for as long as it likes.
struct Texts
{
    xr_string version;
    xr_string message; // why the last step failed, for the log
    xr_vector<Notes> notes;

    // A release with a HIGHER MAJOR than the installed one. It is not an update: a new major
    // breaks compatibility with saves and mods, so it is announced separately and installed
    // by hand into its own folder. Independent of everything above - a player on 1.99.0 can
    // be offered 1.99.1 here AND told that 2.1.0 exists.
    xr_string majorVersion;
    xr_string majorUrl;
    xr_vector<Notes> majorNotes;
};

// Cheap enough for every frame.
struct Snapshot
{
    State state{State::Idle};
    std::shared_ptr<const Texts> texts; // never null
    // The whole download: the update itself and the content its version adds, which is fetched
    // before the update is armed.
    u64 downloadedBytes{};
    u64 totalBytes{};
    Payload payload{Payload::Full};
    // Of a download the disk had no room for, zero otherwise.
    u64 spaceRequired{};
    u64 spaceFree{};
    bool majorDismissed{};
};

void StartCheck();
bool StartDownload();
// The release is offered again; what was fetched stays, and the next download goes on from it.
void StopDownload();
// Starts the updater, which waits for this game to end. True when it was started: the caller quits the game.
bool RestartAndApply();
void Dismiss();
// Hides the major-release notice for this session only; the checkbox inside it is what turns
// it off for good (SetMajorNoticeEnabled).
void DismissMajor();
void OpenMajorReleasePage();
Snapshot GetSnapshot();
void Shutdown();

// Whether the major-release notice may appear. It covers ONLY that notice: updates inside the
// installed major line are always checked, because those are the ones a player is expected to
// take. Mirrored by the Game options checkbox and by the one inside the notice itself, and
// persisted through the console command `dar_major_update_notice`.
bool MajorNoticeEnabled();
void SetMajorNoticeEnabled(bool enabled);
}
