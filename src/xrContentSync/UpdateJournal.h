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
#include <string>

namespace UpdateJournal
{
// Held by the updater while it changes the installation.
inline constexpr wchar_t MutexName[] = L"Local\\DeadAirRefined.Update";

std::filesystem::path Backups(const std::filesystem::path& root);

// Written through to the disk. `backup` is a folder of Backups().
bool Begin(const std::filesystem::path& root, const std::filesystem::path& backup);
void End(const std::filesystem::path& root);

bool Unfinished(const std::filesystem::path& root);
// The snapshot the journal names, empty when it names none that is there.
std::filesystem::path Backup(const std::filesystem::path& root);

// Starts the updater to put the snapshot back and `commandLine` after it. True when that is under
// way, by this call or already: the caller has to leave.
bool StartRecovery(const std::filesystem::path& root, const std::wstring& commandLine);
} // namespace UpdateJournal
