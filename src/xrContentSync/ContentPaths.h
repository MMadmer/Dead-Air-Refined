// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Where everything lives, answered once.
//
// Three processes need these paths - the engine at filesystem init, the game's content
// service, and the standalone updater - and only the engine has an FS to ask. Deriving them
// by hand in each place is how the game ends up reading a latch the updater wrote somewhere
// else, so all three take them from here.

#include <filesystem>

namespace ContentPaths
{
// Everything is relative to the installation root: the directory holding the executable and
// the engine DLLs, which is `{app}` to the installer.
struct Layout
{
    std::filesystem::path root;

    // Set only for an engine started on another fs config (`-fsltx` naming a file outside the
    // installation): what that run records - the state cache and its latch - lives in the
    // config's app data, and the bundles are the ones its `$arch_dir$` names. Empty for the
    // installation itself, the installer and the updater.
    std::filesystem::path session;
    std::filesystem::path archives;

    std::filesystem::path Meta() const { return root / L".dead-air-x64"; }
    std::filesystem::path Manifest() const { return Meta() / L"content-manifest.txt"; }
    // The files of the game itself, in an installation that downloaded them (ContentManifest::AddGame).
    std::filesystem::path Game() const { return Meta() / L"game-files.txt"; }
    std::filesystem::path Records() const { return session.empty() ? Meta() : session; }
    std::filesystem::path State() const { return Records() / L"content-state.txt"; }
    std::filesystem::path Latch() const { return Records() / L"content-incomplete.txt"; }
    // The installation's own records, whoever reads them.
    std::filesystem::path InstalledState() const { return Meta() / L"content-state.txt"; }
    std::filesystem::path InstalledLatch() const { return Meta() / L"content-incomplete.txt"; }

    // Downloads land here and are only ever moved into `database\` after their hash matches,
    // which is what makes a partial file structurally unable to become a mounted bundle. It
    // sits under the meta directory so it shares a volume with nothing that matters and is
    // trivially findable by a player wondering where the gigabytes went.
    std::filesystem::path Cache() const { return Meta() / L"content-cache"; }

    // What a version that is not installed yet asks for: the installer lays both lists here before the fetch.
    std::filesystem::path PendingManifest() const { return Cache() / L"pending-manifest.txt"; }
    std::filesystem::path PendingGame() const { return Cache() / L"pending-game.txt"; }

    // Progress and result files for a fetch driven by another process (the installer wizard).
    std::filesystem::path FetchProgress() const { return Cache() / L"content-fetch-progress.txt"; }
    std::filesystem::path FetchResult() const { return Cache() / L"content-fetch-result.txt"; }

    // Where mounted bundles live. Fixed, not read from fsgame.ltx: the installer and the
    // uninstaller write here by absolute path, so a content system that resolved it from data
    // could fetch into a directory the game never mounts and re-download forever. A run on
    // another fs config reads the archives its config names and never repairs them.
    std::filesystem::path Database() const { return archives.empty() ? root / L"database" : archives; }
};

// The named mutex a content fetch holds for its lifetime. The installer's wizard page polls it
// to tell "still working" from "died without writing a result".
inline constexpr wchar_t FetchMutexName[] = L"Local\\DeadAirRefined.ContentFetch";

// The named mutex the running game holds. Inno's AppMutex checks it so an install or uninstall
// refuses while the game has files open.
inline constexpr wchar_t GameMutexName[] = L"Local\\DeadAirRefined.Game";
}
