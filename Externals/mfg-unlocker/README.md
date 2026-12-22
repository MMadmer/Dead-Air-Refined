# Universal MFG Unlocker 1.8.0 (vendored binary)

NVIDIA DLSS frame generation and its multipliers on the GeForce RTX 20 and 30 of the Vulkan renderer
(`docs/dead-air/VULKAN_RENDERER.md`, section 7.1). Plain vendor drop, nothing here is modified.

| | |
| --- | --- |
| Author | Michael Robles (`dashdogy`), https://github.com/dashdogy/MFG-Unlocker |
| Version | 1.8.0, tag `v1.8.0` |
| Source | https://github.com/dashdogy/MFG-Unlocker/releases/download/v1.8.0/MFGUnlocker-v1.8.0.zip |
| Archive | 6,536,720 bytes; its SHA-256 equals the release's `SHA256SUMS.txt` (checked after download) |
| `bin/MFGUnlocker.dll` | 18,035,712 bytes, SHA-256 `a47812c928da82cb759a4bb1da013d8a6cb3ccbbe75115b362f7b681f072f795`, not signed |
| Licence | MIT (`license.txt`), except the program data named in `NOTICE.md` |

## Licences

- `license.txt`: the MIT licence of the project. Its notice is in every copy of the game, in
  `ThirdPartyLicenses.txt`.
- `NOTICE.md` and `licenses/xess-frame-generation-programs.txt`: the module embeds program data derived from Intel's
  XeSS SDK. That data is Intel's work under Intel's terms (`Externals/xess/LICENSE.txt`), not under the MIT licence.
  The game never runs it: it is the module's path for other vendors' frame generation.
- `licenses/`: Dear ImGui, MinHook and Ultimate ASI Loader, which the module contains.

- `NOTICE.md` also names NVIDIA's `sl.interposer.dll`, which the archive carries for games without DLSS: it is not
  taken from there (the game ships its own, `Externals/streamline`).

All of them are the files of the repository at the tag `v1.8.0`.

## Use

`da_streamline.cpp` (`sl_unlock_dlssg`) loads the module from the executable's folder, before Streamline starts, when
the GPU is a GeForce RTX 20 or 30 and the player has chosen a DLSS multiplier. It changes NVIDIA's runtime in the
memory of the game's process and no file. The module keeps its files in the folder `MFG-Unlocker` beside the
executable (and moves there what a version before 1.8.0 left beside it); the engine turns its window and its log off
in `MFG-Unlocker\RTX40MFG-UI.ini`.

An update: replace `bin/MFGUnlocker.dll` and the licence files with those of one release, then this table, and check
2x, 4x and 6x on an RTX 20 or 30.
