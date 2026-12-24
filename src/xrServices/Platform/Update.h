// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// How an update of the game reaches an installation on this system (docs/dead-air/AUTO_UPDATE.md).
namespace Platform
{
#ifdef _WIN32
// The game downloads what differs, and its updater puts it in place.
constexpr bool kUpdatesItself = true;
constexpr const char* kUpdateAsset = "-Update.zip";
#else
// The player downloads the package of the new version and starts its setup over the installation.
constexpr bool kUpdatesItself = false;
constexpr const char* kUpdateAsset = "-Linux.tar.gz";
#endif
} // namespace Platform
