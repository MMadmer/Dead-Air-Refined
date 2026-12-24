// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What makes an update of the installation one step: all of it, or none.
//
// Before the updater changes the first file it writes a journal that names the snapshot of the
// files as they were, and removes it when the last one is in place. A journal that is there while
// no updater works means a crash or a power cut in between: the installation is part old, part new.
// The game finds it before it reads anything, starts the updater to put the snapshot back
// (--recover) and leaves; the updater starts the game again.

#include <filesystem>
#include <string_view>

namespace UpdateJournal
{
// Held while the installation is changed: by the game from the moment it prepares the updater, and by
// the updater until it ends.
inline constexpr char MutexName[] = "Local\\DeadAirRefined.Update";

// Where the player finds Setup, which puts right an installation the snapshot cannot.
inline constexpr char SetupPage[] = "https://github.com/MMadmer/Dead-Air-Refined/releases/latest";

std::filesystem::path Backups(const std::filesystem::path& root);

// `write` puts a text into a file, through to the disk. `backup` is a folder of Backups() that is on
// the disk already.
using Write = bool (*)(const std::filesystem::path& path, std::string_view text);
bool Begin(const std::filesystem::path& root, const std::filesystem::path& backup, Write write);
void End(const std::filesystem::path& root);

bool Unfinished(const std::filesystem::path& root);
// The snapshot the journal names, empty when it names none that is there.
std::filesystem::path Backup(const std::filesystem::path& root);
} // namespace UpdateJournal
