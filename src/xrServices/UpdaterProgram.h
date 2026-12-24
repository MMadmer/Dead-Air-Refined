// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <filesystem>
#include <vector>

// The updater as the game starts it. It changes files the game has open, its own among them, so a copy of it works out of the
// update's cache when this program has left, and starts this program again by the line it was started with.
namespace UpdaterProgram
{
enum class Start
{
    Done,   // this program has to leave
    Taken,  // an updater works in this installation already
    Failed,
};
// `folder`, below the update's cache, takes the copy and the line. What every run of the updater is told is added to `arguments`.
Start Launch(const std::filesystem::path& root, const std::filesystem::path& folder, std::vector<std::filesystem::path> arguments);

// Before this program reads a file of the game: an update that was cut off left files of two versions. Starts the updater to put
// the old ones back, or tells the player that it cannot be done. True: this program has to leave.
bool Recover();
} // namespace UpdaterProgram
