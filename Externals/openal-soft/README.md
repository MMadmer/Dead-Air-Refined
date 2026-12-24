# OpenAL Soft 1.25.2 (vendored subset)

The mixer of the sound engine (`src/xrSound`): the output device, the voices, headphones (HRTF), stereo and
surround, the room effects (EFX), and the loopback device the offline check renders through. Plain vendor drop, not
a submodule; nothing here is modified.

| | |
| --- | --- |
| Version | 1.25.2 (the Windows version resource of the package still says 1.25.1) |
| Source | https://openal-soft.org/openal-binaries/openal-soft-1.25.2-bin.zip (18,574,944 bytes); the code: https://github.com/kcat/openal-soft, tag `1.25.2` |
| Archive | SHA-256 `67a0c4b800bd860c93c04f38caf8cbe4875f9c84700ac430efc451f70e265434` |
| Licences | GNU LGPL 2 or later (`COPYING`); parts under BSD 3-Clause (`BSD-3Clause`) and the PFFFT licence (`LICENSE-pffft`) |

## What was taken

| File | From the package | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| `bin/x64/OpenAL32.dll` | `bin/Win64/soft_oal.dll`, renamed as its own documentation says | 3,834,368 | `3963b06e319180700be0bcc0d027336664bb3a4975876b4a5442f10746fab5b4` |
| `lib/x64/OpenAL32.lib` | `libs/Win64/OpenAL32.lib` | 100,466 | `3bf5b10b01a6d5639893fd962e57ca54bb3e5dea64d2977a27cb9afda437308e` |
| `include/AL/*.h` | `include/AL` | | |

Left out on purpose: the router (`router/Win64/OpenAL32.dll`). It stands between the game and the implementation and
passes on what every OpenAL has, so the events of the system's devices and the loopback device are not there to be
asked for.

## Build and runtime use

CMake (`cmake/XRay.Dependencies.cmake`): the target `OpenAL::OpenAL`; `xray_stage_windows_runtime` copies the DLL
next to `xrEngine.exe`, and `packaging/dead-air-x64/installer/runtime-files.txt` lists it. Headers are included as
`<AL/al.h>`. Functions of extensions are taken with `alcGetProcAddress` / `alGetProcAddress`, never from the import
library, which exports a few of them by accident.

A system with an OpenAL Soft of its own (Linux) links that one.

## Obligations (GNU LGPL)

The library is a separate DLL that a player may replace with a build of his own; it is shipped unmodified; its
licences ship in `ThirdPartyLicenses.txt`, with the address of its source code.
