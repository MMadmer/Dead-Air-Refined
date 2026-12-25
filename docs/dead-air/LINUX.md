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

What Windows alone has is not offered there: DLSS and its frame generation, XeSS, Reflex, mods that bring a `.dll` of their own.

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
- `.dead-air-x64/linux-files.txt` lists the files of the version: an update removes what the new one dropped, the removal
  removes exactly these files, the content and the files of the game it brought.
- While the game runs nothing changes: it shares a lock on the file of its program, and the setup asks for the whole of it, and
  for the folder of its records, which one setup at a time holds.
- The setup stays in the installation, for the repair and the removal, and writes the entry of the desktop's menu.

**Updates.** The game updates itself as it does on Windows ([`AUTO_UPDATE.md`](AUTO_UPDATE.md)): it looks for a release with
`Dead-Air-Refined-<version>-Linux-Update.zip`, fetches what differs and the new content, and starts a copy of `dead-air-setup`,
which waits for the game to end, puts the update in place as one step and starts the game again. A new version that asks for a
library the system lacks is taken back, and the player is told which one it is. Where the programs of both systems stand in one
folder, the game of Windows is updated first, as its update brings the files both share: until then the game of Linux offers
none.

## Building the package

The programs are built by `cmake --preset linux-x64 && cmake --build --preset linux-x64-release --target xr_3da DeadAirSetup`
([`DEPENDENCIES.md`](DEPENDENCIES.md) names the packages of the distribution). Their debug information lies beside
them as `<file>.debug` and does not ship.

The rest of the package is what the installer for Windows is made from, so it is made after it:

```powershell
python tools\package\release.py linux artifacts\Dead-Air-Refined-<version>-update-files <the Linux bin\Release> artifacts\Dead-Air-Refined-<version>-Linux.tar.gz
```

It writes the archive for updates beside the package, `Dead-Air-Refined-<version>-Linux-Update.zip`, and keeps the debug
information in `artifacts\symbols\.build-id`. The update pack of that archive is made as the one of Windows is:

```powershell
python tools\package\update_pack.py engine --archive artifacts\Dead-Air-Refined-<version>-Linux-Update.zip --out artifacts\Dead-Air-Refined-<version>-Linux-Update.pack
```
