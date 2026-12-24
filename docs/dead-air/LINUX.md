# Dead Air: Refined on Linux

The game is one program for both systems: what differs lies in the platform layers
([`ENGINE_ARCHITECTURE.md`](ENGINE_ARCHITECTURE.md), section 8). Archives, saves, mods, XMS modules and scripts are the
same files, and a folder of the game can be carried from one system to the other.

## What it needs

- x86-64, glibc 2.38 or newer (Ubuntu 24.04, Fedora 39, Debian 13, a current Arch or SteamOS).
- A graphics card and a driver with Vulkan 1.3.
- From the distribution: `libpango`, `libcairo`, `libharfbuzz`, `libglib` (texts of the community pages), `libcurl` and
  OpenSSL 3 (the network), `libopenal`, `libvorbis`, `libogg`, `libtheora` (sound and video), `liblzo2` (archives). The setup names
  the ones that are missing. SDL and the library of C++ are inside the program.

What Windows alone has is not offered there: DLSS and its frame generation, XeSS, Reflex, the diagnostic report program, mods that
bring a `.dll` of their own.

## Names of files

The engine writes a name with `\`, in the text page of the game and in any letter case, as the archives and the mods
do. `src/xrCore/DiskFiles.h` finds the file that is meant on a disk that tells names by their case, so a mod made on Windows needs
no renaming.

## Installation

The package is `Dead-Air-Refined-MAJOR.MINOR.PATCH-Linux.tar.gz`: the setup `dead-air-setup`, `files/` - the
installation as it is laid down - and the list of the files of the game itself.

```
./dead-air-setup [folder]            installs, or updates what is there
./dead-air-setup --repair [folder]   checks every file of the content and brings back what is wrong
./dead-air-setup --remove [folder]   removes the game; saves, modules and mods stay
```

Its source is `packaging/dead-air-x64/linux/Setup.cpp`, and its rules are those of the setup for Windows
([`CONTENT_BUNDLES.md`](CONTENT_BUNDLES.md), "Install, update and uninstall"), by the same code of `xrContentSync`:

- Over a Dead Air 0.98b of the player's own its files stay as they are. Into an empty folder the whole game comes, and the
  installation then answers for its files (`.dead-air-x64/game-files.txt`). A folder with anything else in it is refused.
- Everything is downloaded and checked before the installation changes. A cut download goes on at the next start.
- Then the mark `content-incomplete.txt` is laid down, the files follow one step each with the program last, the content is
  committed, and the mark goes. A game that starts over a cut installation repairs it.
- `.dead-air-x64/linux-files.txt` lists what the setup laid down: an update removes what the new version dropped, the removal
  removes exactly these files, the content and the files of the game it brought.
- While the game runs nothing changes: it shares a lock on the file of its program, and the setup asks for the whole of it.
- The setup stays in the installation, for the repair and the removal, and writes the entry of the desktop's menu.

**Updates.** The game looks for new versions as it does on Windows, counts a release that has a package for Linux, and shows the
offer with the changes. Its button opens the page of the release: the player starts the setup of the new package over the
installation. New content that is there already is not downloaded again.

## Building the package

The programs are built by `cmake --preset linux-x64 && cmake --build --preset linux-x64-release --target xr_3da DeadAirSetup`
([`DEPENDENCIES.md`](DEPENDENCIES.md) names the packages of the distribution). Their debug information lies beside
them as `<file>.debug` and does not ship.

The rest of the package is what the installer for Windows is made from, so it is made after it:

```powershell
python tools\package\release.py linux artifacts\Dead-Air-Refined-<version>-update-files <the Linux bin\Release> artifacts\Dead-Air-Refined-<version>-Linux.tar.gz
```
