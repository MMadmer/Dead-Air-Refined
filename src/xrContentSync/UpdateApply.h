// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Puts an update into an installation as one step: all of it, or none (UpdateJournal.h, docs/dead-air/AUTO_UPDATE.md, "Update
// application"). The updaters of both systems are this and what their system asks for beside it.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace UpdateApply
{
// The exit code of an updater, which the player is told when it is not Done.
enum Code : int
{
    Done = 0,
    GameRuns = 10,
    NoArchive = 11,
    NoStage = 12,
    BrokenArchive = 13,
    WrongContents = 14,
    NoSnapshot = 15,
    NotLaid = 16,
    MaintenanceFailed = 17,
    NotSettled = 18,
    NoRestart = 19,
    PatchDoesNotFit = 24,
    NoMaintenance = 25,
    NotRecovered = 28,
    NotStartable = 29
};

struct Update
{
    std::filesystem::path root;
    std::filesystem::path archive; // in a cache of its own, which takes the unpacked files as well
    std::string version;
    std::string digest; // "sha256:" and the hash of the archive
    // What the installation holds by its own list: the files of it the new version does not name are removed.
    std::vector<std::filesystem::path> held;
    // What the work between writes itself: put back with the rest, and never removed by an update.
    std::vector<std::filesystem::path> records;
};

// What a system does between the files and the end of the journal, with the unpacked ones at hand. A file it changed or removed
// is put in place again.
using Between = std::function<int(const std::filesystem::path& stage)>;

// A patch that does not fit is remembered in .dead-air-x64/patch-rejected.txt: the game fetches the whole archive then.
int Run(const Update& update, const Between& between = {});

// Puts back what an update that was cut off had changed. A snapshot that lacks a part is not touched and keeps its journal: half
// of the old files over half of the new ones would pass for an installation.
bool Recover(const std::filesystem::path& root);
// Forgets an update that was cut off: whoever calls has put every file in place.
void Forget(const std::filesystem::path& root);

// The names of a list, one a line, without the ones that lead out of the installation.
std::vector<std::filesystem::path> ReadNames(const std::filesystem::path& list);

// What the player reads when a run has failed, in UTF-8.
std::string FailureText(const std::filesystem::path& root, int code, bool russian);
} // namespace UpdateApply
