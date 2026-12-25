// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// How an update of the game reaches an installation on this system (docs/dead-air/AUTO_UPDATE.md).
namespace Platform
{
// The archive of a release this system updates out of, the pack beside it, the updater of an installation and the name of its copy
// that works. Where the programs of both systems stand in one folder, kOtherUpdater is the file of the other one's: the update of
// its programs, which bring the files both share, comes first.
#ifdef _WIN32
constexpr const char* kUpdateArchive = "-Update.zip";
constexpr const char* kUpdatePack = "-Update.pack";
constexpr const char* kUpdater = "DeadAirUpdater.exe";
constexpr const char* kUpdaterCopy = "ApplyUpdate.exe";
constexpr const char* kOtherUpdater = nullptr;
#else
constexpr const char* kUpdateArchive = "-Linux-Update.zip";
constexpr const char* kUpdatePack = "-Linux-Update.pack";
constexpr const char* kUpdater = "dead-air-setup";
constexpr const char* kUpdaterCopy = "apply-update";
constexpr const char* kOtherUpdater = "DeadAirUpdater.exe";
#endif
} // namespace Platform
