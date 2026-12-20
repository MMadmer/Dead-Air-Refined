# Universal MFG Unlocker 1.7.3 (vendored binary)

NVIDIA DLSS frame generation and its multipliers on the GeForce RTX 20 and 30 of the Vulkan renderer
(`docs/dead-air/VULKAN_RENDERER.md`, section 7.1). Plain vendor drop, nothing here is modified.

| | |
| --- | --- |
| Author | Michael Robles (`dashdogy`), https://github.com/dashdogy/MFG-Unlocker |
| Version | 1.7.3, tag `v1.7.3` |
| Source | https://github.com/dashdogy/MFG-Unlocker/releases/download/v1.7.3/MFGUnlocker-v1.7.3.zip |
| Archive | 5,365,303 bytes; its SHA-256 equals the release's `SHA256SUMS.txt` (checked after download) |
| `bin/MFGUnlocker.dll` | 15,880,704 bytes, SHA-256 `ae31d1d40ad47c017e7a61c94b40ee828475ebc544bf4a84711c70b7fa46db7c`, not signed |
| Licence | MIT (`license.txt`), except the program data named in `NOTICE.md` |

## Licences

- `license.txt`: the MIT licence of the project. Its notice is in every copy of the game, in
  `ThirdPartyLicenses.txt`.
- `NOTICE.md` and `licenses/xess-frame-generation-programs.txt`: the module embeds program data derived from Intel's
  XeSS SDK. That data is Intel's work under Intel's terms (`Externals/xess/LICENSE.txt`), not under the MIT licence.
  The game never runs it: it is the module's path for other vendors' frame generation.
- `licenses/`: Dear ImGui, MinHook and Ultimate ASI Loader, which the module contains.

All of them are the files of the repository at the tag `v1.7.3`.

## Use

`da_streamline.cpp` (`sl_unlock_dlssg`) loads the module from the executable's folder, before Streamline starts, when
the GPU is a GeForce RTX 20 or 30 and the player has chosen a DLSS multiplier. It changes NVIDIA's runtime in the
memory of the game's process and no file. The engine turns its window and its log off in `RTX40MFG-UI.ini` beside
the executable; the module writes `RTXMFG-Universal.status.json` there as well.

An update: replace `bin/MFGUnlocker.dll` and the licence files with those of one release, then this table, and check
2x, 4x and 6x on an RTX 20 or 30.
