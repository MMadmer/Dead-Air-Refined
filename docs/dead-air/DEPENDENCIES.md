# Dead Air: Refined x64 dependencies

This file records the dependency state used by the Windows x64 runtime. A version is upgraded only when its public API, binary ABI, and Dead Air behavior remain compatible with the engine.

## Source submodules

| Component | Revision | Notes |
| --- | --- | --- |
| Dear ImGui | `v1.93.1-docking` (`144727fad`) | The docking branch's release tag. |
| litehtml | `c1a9da2f` (upstream `v0.10`, `9bc84b8b`) | Two changes on top, on the branch `dependencies/litehtml`: a table's rows and columns start with pixels, not with whole numbers, and its parser compiles without a warning. Static HTML/CSS layout (BSD-3-Clause) for the menus' community panel; drawn by `src/xrInterface/Views/Services/CommunityHtmlCanvas.cpp` with Direct2D and DirectWrite. |
| LuaJIT | `64b89d7910` (upstream v2.1 `b82d612f`, 2026-11-28) | Dead Air fork of the upstream rolling release, see [LuaJIT](#luajit). Linked into `xrEngine.exe`. |
| Luabind | `d31d7e4` | Dead Air integration revision; its changes to the collector's work, the glue of a call and the size of a registration are in `LUA_RUNTIME.md`. |
| mimalloc | `v3.7.2` (`d152301e37`) | Static allocator built from pinned source for each configuration. |
| SDL3 | `3.4.22` (`release-3.4.22`, `4efb4a0d95`) | Static, built from pinned source, without the subsystems the engine does not use (`Externals/CMakeLists.txt`). |
| zlib | `v1.4` (`99623ef70`) | Built with warnings enabled and treated as errors. |

A change of LuaJIT, Luabind or litehtml that has no commit on its branch yet is a file of `patches/`, one for each
change, and is applied to a checked out submodule with `git -C Externals/<library> apply ../../patches/<name>.patch`. When it
is committed to the branch the revision above goes up, and the file goes.
The check `submodules` of `tools/check.py` asks the servers for every pinned revision, those inside another submodule
too, and names the patches that are left: until it passes, nobody but this machine can build the commit.
`git config push.recurseSubmodules check` makes git itself refuse a push that is ahead of its submodules.

## The libraries of the scripts

`marshal` (lua-marshal), `string.pack` (lua_pack) and the functions of lua_extensions lie in `src/xrScriptEngine/Libraries` as
sources of the engine, their licences beside them (`Licences.txt`): each is a few hundred lines that no longer change where they
come from, and the bytes `marshal` writes are a part of the save's format. `lfs` is the engine's own (`LuaFiles.cpp`): the functions
and the answers of LuaFileSystem 1.8.0 over `src/xrCore/Platform`, so a script's names of files mean what they mean to the engine.

- `marshal` writes a callback of a save as source and names a function it cannot read; the tests of `lua_tests.cpp` hold its bytes.
- `string.unpack` believes no length that the bytes state: what does not fit into what is left ends the reading.

## LuaJIT

The engine runs upstream LuaJIT v2.1 with a short list of changes on top, each of them a separate
commit on the `dependencies/luajit` branch. LuaJIT, Luabind and litehtml are taken from the `dependencies/*`
branches of this project's repository: a revision named here is pushed there before the commit that names it.

LuaJIT is built without `LJ_GC64` (`LUAJIT_DISABLE_GC64`), and that is a compatibility decision, not
an oversight. A save carries Lua closures as dumped bytecode, written either by the original x86
game (LuaJIT 2.0) or by an earlier Refined build, and both use the one-slot frame layout. The
two-slot layout of `LJ_GC64` numbers the registers of every call differently, so those closures
could be neither run nor translated, and the saves holding them would stop loading.

| Change | Why the engine needs it |
| --- | --- |
| `math.mod`, `string.gfind` | Lua 5.0 names the game scripts still use. |
| C-style comments, `lj_allow_escape_sequences()` | The lexer accepts what the original script engine accepted. |
| `coroutine.cstacksize` | Scripts written for LuaJIT 1.1 call it. |
| `lua_gc(LUA_GCTIMEOUT)` | Time-boxed collection behind `lua_gc_method 2` (the counter's ticks converted to nanoseconds; raw ticks made the box a hundred times longer). |
| `luaJIT_gcframe()` | The collector's implicit steps take at most a set time a frame; see `LUA_RUNTIME.md`. |
| `luaJIT_gcspare()` | A cycle under way or due takes the time a frame has to spare; see `LUA_RUNTIME.md`. |
| `luaJIT_udata_nofinalize()`, marked userdata set aside | The atomic phase no longer walks every userdata alive in one go; see `LUA_RUNTIME.md`. |
| `luaJIT_udata_fastindex()` | The interpreter and the JIT look luabind instances' members up themselves instead of calling luabind's `__index` and `__newindex`; see `LUA_RUNTIME.md`. |
| `luaJIT_udata_instance()` | luabind tells its instances from other userdata in one call for every argument of a class type. |
| LuaJIT 2.0 bytecode in `lj_bcread.c` | Closures inside saves of the original game. |
| String IDs derived from content | Upstream hashes a table key by an ID handed out when its string is interned, so `pairs()` order depends on the history of the session. Scripts save state with one `pairs()` walk and load it with another, in another session. The ID is the unseeded LuaJIT 2.0 hash again, which also keeps the order existing saves were written in. |
| Casts at four sites | The LuaJIT target builds without a single warning at `/W3`. |
| Low-address arena | See below. |
| A bit of its own for `PROTO_BITOP` | Upstream keeps "uses the bit operators" in the bit of the counter that tells how many closures a function has made. A function with bit operators counted as made many times and was recorded as such, and one made four times was dumped as using them. The byte of a dump is unchanged. |

Without `LJ_GC64` every GC object has to live below 2 GB, and stock LuaJIT asks the kernel for
that memory piecemeal, whenever a state grows. The engine maps its archives, more than 16 GB of
views, before the first state exists. Where Windows puts a view is a matter of ASLR policy: with
bottom-up randomization, the default, the views land far above 4 GB; with it switched off (a
common "gaming tweak", and the default of some stripped-down Windows builds) they are packed from
the lowest address up and the range below 2 GB is gone before LuaJIT gets any of it. The game then
died during device creation with dozens of `not enough memory` lines, or with `Cannot initialize
script virtual machine`, on a machine with plenty of free RAM.

LuaJIT therefore reserves its memory before the program's first instruction, in a thread-local
storage callback the loader runs (`lj_alloc.c`; a build of LuaJIT as a DLL does it when it is loaded): the largest free blocks below 2 GB, up to 1.5 GB, as address
space without commit charge. All states are served from that arena in 64 KB pages, the kernel is
the fallback behind it, and `luaJIT_lowmem()` reports the numbers. The engine prints them once at
startup and next to every Lua allocation failure:

```
* LuaJIT low memory: 1536 MB reserved in 1 region(s), 0 MB in use, peak 0 MB, 0 MB outside the arena
```

A line starting with `!` instead means that less than 512 MB could be reserved or that an
allocation failed; the numbers tell a starved process (`reserved` small) from scripts that really
used their memory up (`in use` close to `reserved`).

`GrizzlyTests lua_memory` takes the address space below 2 GB away from its process and runs a
workload, an exhaustion and a two-thread case on top. `GrizzlyTests lua` holds the order tables are
walked in and the bytes `marshal` writes to their goldens, which is the check to repeat after every
LuaJIT update. `tools\qa\luajit-lowmem\Run-LowMemEngineBoot.ps1 -Rig <clone>` boots a
QA clone with bottom-up ASLR switched off for the engine process alone and waits for a loaded
level; `qa_luajit_probe.script` adds a save for a second process to load.

## Vendored source and generated bindings

| Component | Version or revision | Notes |
| --- | --- | --- |
| parallel-hashmap | 2.1.0 | Swiss-table containers used by engine lookup structures: `phmap.h` and what it includes, without the B-trees and the dump. |
| DirectXMesh | may2026 `8c6fdb1c` | The vertex-declaration helpers of `FlexibleVertexFormat.h` (MIT), ported into `src/Layers/Vulkan/Core/gvk_vertex.h`; nothing of the library itself is vendored. |
| Zstandard, the decoder alone | 1.5.7 | Plain files under `Externals/zstd` (BSD): unpacks the records of an update pack and of a bundle's pack. The packing side is Python's `zstandard` package on the release machine. |
| Jolt Physics | 5.7.0 (`cf16769b`) | Plain files under `Externals/jolt` (MIT; its README: what was taken, how it is built): the solver of `src/xrPhysics/Solver`. Unmodified, compiled for the x64 baseline, one sequence of roundings under every compiler. |
| Khronos Vulkan-Headers | `v1.4.372` (`VK_HEADER_VERSION 372`, tag archive from https://github.com/KhronosGroup/Vulkan-Headers) | Plain files under `Externals/Vulkan-Headers` (`include/vulkan`, `include/vk_video`, `LICENSE.md`: Apache-2.0 / MIT): the C headers, unmodified, without the C++ bindings (`*.hpp`, `*.cppm`); the include directory of `xrVulkanCore`, published to every target that links it. SDL keeps its bundled copy for its own sources. |

## Built and packaged x64 libraries

| Component | Version | Notes |
| --- | --- | --- |
| OpenAL Soft | 1.25.2 package | `Externals/openal-soft` (its README: origin, hashes, licences). The implementation itself is `OpenAL32.dll`; the router is not shipped. |
| libogg | 1.3.6 (`06a5e026`) | Rebuilt with embedded debug information and the dynamic MSVC runtime. |
| libvorbis | 1.3.7 (`e3c9861f`) | Rebuilt with embedded debug information and the dynamic MSVC runtime. |
| libtheora | `28fd5ec7` | Pinned upstream revision, rebuilt with the dynamic MSVC runtime. |
| LZO | 2.10 | Packaged compatibility build using the dynamic MSVC runtime. On Linux the system's `liblzo2`, with the headers of `sdk`. |

What the `linux-x64` preset takes from the distribution: Clang 21, CMake, Ninja, and the libraries with their development files -
LZO, OpenAL, Ogg, Vorbis, Theora, Pango with Cairo and HarfBuzz, `libcurl` and OpenSSL 3 (`xrNet` below); [`LINUX.md`](LINUX.md)
says what a player's system has to have. DXC's own Linux library lies in `Externals/dxc/bin/linux-x64`. Everything else is built from the
same pinned sources as on Windows; SDL is built with its Vulkan part there (the renderer asks it for a surface), and LuaJIT
with `Externals/LuaJIT-proj/script_files.h`, by which a script's `io.open` finds the files a Windows name means (`cmake/XRay.Dependencies.cmake`; what differs by the system is in
`XRay.Dependencies.Windows.cmake` and `XRay.Dependencies.Linux.cmake`). The preset looks for libraries in the
distribution alone, not beside the programs of `PATH`: under WSL those are the ones of Windows.

## Compatibility-pinned components

These components cannot be replaced with an unrelated modern library without changing game behavior or removing supported features.

| Component | State | Reason |
| --- | --- | --- |
| Diagnostic reports | Engine-native implementation | BugTrap was removed from the runtime. Dead Air: Refined now creates compact anonymous session and crash reports without an external crash-handler DLL. |

The Discord status is the engine's own client of Discord's local pipe (`src/xrEngine/discord_presence.cpp`): no SDK
and no DLL. The room, reverb and occlusion of a sound go through OpenAL's EFX extension, whose headers come with
OpenAL Soft.

## Upscaler and frame generation SDKs

Added for 1.5.0 (DLSS, FSR and frame generation, see `VULKAN_RENDERER.md`, sections 5 and 7). All of them are plain
vendor drops under `Externals/`, not submodules; each folder's `README.md` records the source URL,
the SHA-256 of every file and how to update it. The CMake targets live in
`cmake/XRay.Dependencies.Windows.cmake`, and `xray_stage_windows_runtime` copies the runtime DLLs next to
`xrEngine.exe`; every one of them is listed in `packaging/dead-air-x64/installer/runtime-files.txt`,
so the installer ships them and the uninstaller removes them.

| Component | Version | Location | Licence | Runtime files (package size) |
| --- | --- | --- | --- | --- |
| NVIDIA Streamline | 2.14.16 (release zip `streamline-sdk-v2.14.16.zip`, SHA-256 `32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b`) | `Externals/streamline` | MIT (`license.txt`, `3rd-party-licenses.md`) | `sl.interposer.dll`, `sl.common.dll`, `sl.pcl.dll`, `sl.reflex.dll`, `sl.dlss.dll`, `sl.dlss_g.dll`: 3,304,704 bytes |
| NVIDIA DLSS Super Resolution and Frame Generation (NGX) | 310.9.16, as bundled with Streamline 2.14.16 | `Externals/streamline/bin/x64` | NVIDIA RTX SDKs licence (`nvngx_dlss.license.txt`) | `nvngx_dlss.dll` 58,956,912 bytes, `nvngx_dlssg.dll` 7,506,544 bytes |
| NVIDIA Reflex | through `sl.reflex` / `sl.pcl` of Streamline 2.14.16 | `Externals/streamline` | Streamline MIT; Reflex SDK licence (`reflex.license.txt`) | included above |
| Universal MFG Unlocker | 1.8.0 (release zip `MFGUnlocker-v1.8.0.zip`, 6,536,720 bytes; `Externals/mfg-unlocker/README.md`) | `Externals/mfg-unlocker` | MIT (`license.txt`); the program data of Intel XeSS Frame Generation inside under Intel's terms (`NOTICE.md`); Dear ImGui, MinHook and Ultimate ASI Loader under theirs (`licenses/`) | `MFGUnlocker.dll` 18,035,712 bytes |
| AMD FSR SDK (ffx-api) | 2.4.0: upscaler 4.1.2 (FSR 4.1 / FSR 3.1.6 providers), frame generation 4.0.2 / swap chain 4.0.0, Vulkan | `Externals/fidelityfx-sdk` | MIT section of `license.md` (every file taken is in its MIT list), `3rdpartynotice.md` | `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll`, `amd_fidelityfx_framegeneration_vk.dll`: 72,981,808 bytes |
| Intel XeSS SDK (XeSS Super Resolution) | 3.0.2 (release zip, SHA-256 `88b8a373f30e33f3558a77a93e634f11b8132fc3047ea1a8edeead32b8471990`), XeSS-SR 2.0.2 | `Externals/xess` | Intel Simplified Software License (`LICENSE.txt`: binary redistribution unmodified), `third-party-programs.txt` | `libxess.dll` 77,795,704 bytes |

The package grows by 238,581,384 bytes (227.5 MiB) of SDK DLLs, uncompressed.

On Linux (`cmake/XRay.Dependencies.Linux.cmake`):

| Component | Version | Location | Licence | Runtime files (package size) |
| --- | --- | --- | --- | --- |
| NVIDIA DLSS Super Resolution (NGX) | 310.9.16, tag `v310.9.16` of NVIDIA/DLSS | `Externals/dlss` | NVIDIA RTX SDKs licence (`LICENSE.txt`) | `libnvidia-ngx-dlss.so.310.9.16`: 59,481,944 bytes |
| AMD FSR SDK (ffx-api) | 2.4.0, from its sources: FSR 3.1.6, frame generation of FSR 3 and its Vulkan swap chain | `Externals/fidelityfx-sdk/source`, `port` | MIT section of `license.md`, `3rdpartynotice.md` | none: inside the program |

Its CMake targets are `NVIDIA::NGX` (the static library that finds NGX in the driver) and `AMD::FidelityFXAPI` (the static library
`ffx_vulkan`, whose shaders the build compiles with the DXC of `Externals/dxc`).

CMake targets on Windows: `NVIDIA::Streamline` (headers, `sl.interposer.lib` delay-loaded),
`NVIDIA::StreamlineHeaders` (headers only, for `LoadLibrary` + `GetProcAddress`), `AMD::FidelityFXAPI`
(headers only; the loader DLL is loaded by its absolute path at runtime) and `Intel::XeSS` (headers only;
`libxess.dll` is loaded by its absolute path at runtime).

The licence texts of these libraries travel with the game: CMake joins them into `ThirdPartyLicenses.txt`, which
ships beside the executable. A library that lies beside the program is added to the list of its system
(`xray_join_licenses` in `cmake/XRay.Dependencies.Windows.cmake` and `XRay.Dependencies.Linux.cmake`), one that is
linked into it to `XRAY_LINKED_LICENSES` of `cmake/XRay.Dependencies.cmake`.

Obligations that come with the NVIDIA binaries (`nvngx_dlss.license.txt`, `reflex.license.txt`):

- They are redistributed only as object code inside the game, unmodified, with their NVIDIA
  signature (NGX refuses a re-signed DLL), under terms at least as protective as NVIDIA's; no
  reverse engineering. They are not covered by this repository's licence and must not be made
  subject to an open-source licence (RTX SDKs licence 4.e); the Streamline part is MIT.
- Attribution (RTX SDKs supplement 7.1(b)): a game using DLSS must attribute it with the NVIDIA
  marks on the splash screen, in the about box if there is one, and in the credits. Other NVIDIA
  SDKs such as Reflex (7.1(c)): on the credits screen, or in the end-user documentation when there
  is none. The use of NVIDIA marks is subject to NVIDIA's guidelines and approval.
- Release checklist: the RTX SDKs supplement (section 4) requires notifying NVIDIA before a
  commercial release of an application that uses the DLSS SDK, at
  https://developer.nvidia.com/sw-notification (company, publisher and developer, SDK used,
  application name, platform, ship date, link to the product). DLSS is licensed for systems with
  NVIDIA GPUs only; the game offers it only where Streamline, or NGX on Linux, reports support.
- Only the production binaries are shipped; `bin/x64/development` of Streamline is never vendored.

The AMD binaries are redistributed under the MIT terms of `license.md`, whose notice goes into the
third-party notices; the SDK's `Kits/FidelityFX/docs/getting-started/naming-guidelines.md` is the
reference for how the menu names FSR.

One build fact other code relies on: Streamline's `sl_security.h` defines non-inline functions, so
exactly one translation unit per module includes it.

## Shader compiler

The Vulkan renderer compiles the engine's HLSL shaders, ray tracing included, to
SPIR-V with the DirectX Shader Compiler. It is a plain vendor drop under `Externals/dxc`, not a
submodule; its `README.md` records the source, the SHA-256 of the archive and of every file, and what
was left out (the release's `dxil.dll`, which only Direct3D 12 needs). The renderer loads
`dxcompiler.dll` by its absolute path from the executable's directory on the first compile
(`gvk_shader_compile.cpp`).

| Component | Version | Location | Licence | Runtime files (package size) |
| --- | --- | --- | --- | --- |
| Microsoft DirectX Shader Compiler | 1.10.2611 (release zip `dxc_2026_11_26.zip`, SHA-256 `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113`), file version 1.10.2611.19 | `Externals/dxc` | `dxcompiler.dll`: NCSA (`LICENSE-LLVM.txt`) and MIT (`LICENCE-MIT.txt`); the distributables: Microsoft Software License Terms (`LICENSE-MS.txt`) | `dxcompiler.dll` 22,462,304 bytes |

The package grows by 22,462,304 bytes (21.4 MiB) uncompressed. CMake: `XRAY_DXC_RUNTIME_FILES`
(staged by `xray_stage_windows_runtime`). The DXC headers (`dxcapi.h`) come from the Windows SDK
10.0.28000, whose interfaces match this release.

Obligations that come with the Microsoft binary (`Externals/dxc/LICENSE-MS.txt`), recorded here like
the NVIDIA ones because the installer has no licence page:

- It is redistributed only as object code inside the game, unmodified and with its Microsoft
  Authenticode signature, as part of an application that adds significant primary functionality to
  it.
- Distributors and end users must agree to terms that protect them and Microsoft at least as much
  as Microsoft's own terms: whoever redistributes the game passes those terms on for this file,
  which is not covered by this repository's open-source licence.
- No Microsoft trademark or trade dress is used in a way that suggests the game comes from or is
  endorsed by Microsoft.

## Content system components

The content asset system and the network add two first-party static libraries, the system libraries they stand on and two build-time tools. The libraries are written against the standard library alone, because the same translation units have to run in three places: inside `xrCore` before the engine exists, inside `xrGame`, and inside the updater, which runs without the game's files and links a second build of them with the static runtime (`cmake/XRay.Alone.cmake`). One implementation, three users, and no second parser to drift away from the first.

| Component | Kind | Notes |
| --- | --- | --- |
| `xrContentSync` | In-repo static library | `src/xrContentSync`. Manifest format, the state files, and the resolve/fetch/commit pipeline. No dependency on `xrCore` and no engine types. `xrCore`, `xrServices`, `xrGame` and `xr_3da` link the CMake target; `DeadAirUpdater.exe` links its second build, `xrContentSync_alone`, and is byte-copied to `DeadAirContent.exe` so the installer's fetcher and the updater can never drift apart. |
| `xrNet` | In-repo static library | `src/xrNet`. The one network module of the engine: HTTP requests with allowed addresses, limits, ranges that go on where they were cut, redirects and cancellation; SHA-256, ECDSA P-256 verification, AES-256-GCM, base64url, form encoding and JSON. No dependency on `xrCore`: the updates, the Mod Browser, the content, the remote documents, the bug reports and the network of the modules' scripts all ask through it, and `DeadAirUpdater.exe` links its second build, `xrNet_alone`. The system's part is a file per system: `WinHttpTransport.cpp` and `CryptoCng.cpp` on Windows, `CurlTransport.cpp` and `CryptoOpenSsl.cpp` elsewhere. |
| `bcrypt` | Windows system library | Hashes, signatures, sealed documents and random bytes of `xrNet` (`CryptoCng.cpp`). Linked by `xrNet`. |
| `winhttp` | Windows system library | The transport of `xrNet` (`WinHttpTransport.cpp`), with the system's proxies and certificates. Linked by `xrNet`. |
| `ncrypt` | Windows system library | The player's review identity: a key of the Windows key store that signs reviews and never leaves it (`ModCatalog.cpp`). |
| `libcurl` 7.85+ | System library outside Windows | The transport of `xrNet` (`CurlTransport.cpp`), found by CMake. A build for Windows neither needs nor ships it. |
| `OpenSSL` 3 (`libcrypto`) | System library outside Windows | The cryptography of `xrNet` (`CryptoOpenSsl.cpp`), found by CMake. A build for Windows neither needs nor ships it. |
| `converter.exe` (AXRToolset) | External build-time tool | Unpacks `.xdb0`: reads back and checks every archive `GrizzlyPack.exe` writes. Used by `dead_air_x64_content_bundles.ps1` and by the compatibility archive script; `-ConverterPath` overrides where this machine keeps it (`tools/places.py`, `converter`). Not redistributed and not needed to build or run the engine, only to build archives. |
| `GrizzlyPack.exe` | Build-time tool from repo source | Packs a tree into an `.xdb0` archive and compresses the kinds `[compress]` of `groups.ltx` names. `src/utils/GrizzlyPack/GrizzlyPack.cpp`, linked against `xrCore` (the index record, the checksum, the index coder and the decompressor are the engine's own) and the LZO library the engine already links, produced by the normal engine build into `bin\x64\<configuration>\GrizzlyPack.exe`. `New-XdbArchive` runs it for the content bundles and the compatibility archive and refuses to start without it. It never ships. |
| `GrizzlyDelta.exe` | Build-time tool from repo source | Cuts the chunk map (`<bundle>.chunks`) published beside every content bundle. An ordinary CMake target rather than a packaging-script helper: `src/utils/GrizzlyDelta/GrizzlyDelta.cpp`, linked against `xrContentSync` (for the one chunker the clients share) and `xrNet`, produced by the normal engine build (`tools\build\build_x64.ps1`) into `bin\x64\<configuration>\GrizzlyDelta.exe`. `dead_air_x64_content_bundles.ps1` runs it for every bundle and finds it through `-DeltaTool`, which defaults to `bin\x64\Release\GrizzlyDelta.exe` and refuses the run outright when nothing is there. It is a build-side tool only: rebuilding a bundle from its map is `xrContentSync`'s job on the client. |
| `GrizzlyShaders.exe` | Build-time tool from repo source | Compiles every shader permutation the renderer's list of options declares into the pack a release brings, and says whether a pack is of the shaders at hand (`docs/dead-air/vulkan-native/SHADERS.md`, section 6). `src/utils/GrizzlyShaders/GrizzlyShaders.cpp`, linked against `xrVulkanShader`, the renderer's own shader library, and run by `build_shader_pack.ps1` and by the installer's script with the `dxcompiler.dll` the game ships. It never ships. |

A rebuild from a chunk map is an optimisation on top of the bundle format, never a substitute for it: a bundle without a map is downloaded whole, and a rebuilt bundle is accepted only when its hash matches the manifest.

## Build policy

- CMake presets and Ninja Multi-Config are the only supported build pipeline.
- The MSVC toolset is the one `tools/build/toolset.txt` names, here and on the runners: every script that starts the compiler
  asks `tools/build/developer_prompt.ps1` for its environment.
- A build folder is configured and built in a console of the UTF-8 code page (`chcp 65001`), as the build scripts do. The
  compiler names the headers it includes in the console's code page, and Ninja recognises those lines by their bytes: under
  another code page nothing is rebuilt when a header changes.
- Debug, Dev and Release builds use the same source graph. Release is linked with whole-program optimisation and the
  profile of the game at work; Dev is the same code without them, for the turnaround of an edit on the stand and in the
  tests: 22 s from an edit of one file of the game to the program, where the link alone of a Release one takes 200 s. It
  is no program to play: a frame costs the game thread 11.6 ms where Release takes 8.6 (`l01_escape`, 1440p, Extreme).
- Whole-program optimisation is for every module of the engine or for none. The linker resolves a virtual call by the
  overrides it sees, and does not see those of a module compiled apart: see "Tried, measured, rejected" in
  `OPTIMIZATION_PLAN.md`. A library may stay out of it when no virtual function of its own that has a body is called by
  the engine through a base while the override is seen only inside the library. Jolt's `Shape` is such a base: that its
  calls stay virtual rests on `SolverShape.cpp`, which includes the shapes that override them.
- The engine, the renderer and the game are one program: every module of `src` is a library of objects linked into
  `xrEngine.exe`, and so are LuaJIT, luabind, SDL3, mimalloc and Jolt. What stays a DLL is what a vendor ships as one
  (the upscalers, the shader compiler) and `xrVoxel.dll`, which the authoring tool loads as well.
- Engine sources use warnings-as-errors.
- Third-party libraries are rebuilt with the dynamic MSVC runtime where the engine owns their allocation boundary.
- Local compatibility changes are kept as explicit commits or small project-level patches.
- Temporary downloads remain outside tracked source. Bootstrapped local tools
  live under ignored `tools/third_party`; build and package output lives under
  ignored `build` and `artifacts`.
- `tools/build/sweep.py` runs after every build of `build_x64.ps1` over the folder it built: objects no configuration makes
  any more, folders and build files of configurations the presets no longer have and debug files without their program go, and
  a build folder over 40 GB (`--cap-gb`) loses the configuration built longest ago.
- One build runs on a machine at a time, and none beside a measurement: `build_x64.ps1` and `Check-Compile.ps1` take the lock
  `ninja` that the stand's measurements hold (`tools/qa/stand/StandLocks.ps1`).
- The content bundle cache is not build output and the rule above does not apply
  to it. A published bundle can never be replaced, and a repack is not guaranteed
  to reproduce the published bytes, so losing the cache while a release is still
  reachable by players is unrecoverable. `dead_air_x64_content_bundles.ps1`
  therefore makes `-BundleCache` mandatory with no default, so nothing can quietly
  place it under `build`. It belongs in the assets repository working copy, beside
  the built `content-manifest.txt`, whose path is handed to
  `build_dead_air_x64_installer.ps1` explicitly through its mandatory
  `-ContentManifest` - that script has no default for it either - and it is backed
  up with the authoring content tree. Only the scratch
  `-WorkRoot` defaults into `build\content`, and that directory is disposable.
- The authoring content tree that `-SourceRoot` points at has no version-controlled
  backup either, and nothing in this repository can regenerate it. It carries the
  same retention obligation as the bundle cache.
