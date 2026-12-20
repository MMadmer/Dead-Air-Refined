# Dead Air: Refined x64 dependencies

This file records the dependency state used by the Windows x64 runtime. A version is upgraded only when its public API, binary ABI, and Dead Air behavior remain compatible with the engine.

## Source submodules

| Component | Revision | Notes |
| --- | --- | --- |
| AMD AGS SDK | `v6.3.1` (`086c47ed8`) | Pinned public SDK source. |
| DirectXMath | `93e6399d6d` (`may2026-5-g93e6399`) | Header-only SIMD math library built from pinned source. |
| DirectXTex | `oct2025` (`232bbf2e39`) | Static texture-processing library built from pinned source. |
| Dear ImGui | docking `b334d19b6` | Pinned docking revision based on 1.92.9. |
| GameSpy | `5597a6c582` | Pinned OpenXRay fork plus local x64 warning fixes. |
| GLI | `3542f8830` | Pinned upstream revision. |
| litehtml | `v0.10` (`9bc84b8b`) | Static HTML/CSS layout (BSD-3-Clause) for the menus' community panel; drawn by `src/xrGame/ui/CommunityHtmlCanvas.cpp` with Direct2D and DirectWrite. |
| LuaJIT | `b288dc6ecd` (upstream v2.1 `b82d612f`, 2026-11-28) | Dead Air fork of the upstream rolling release, see [LuaJIT](#luajit). The same changes are applied to a pristine upstream checkout by the canonical build wrapper. |
| Luabind | `16be280700` | Dead Air integration revision; its changes to the collector's work are in `LUA_RUNTIME.md`. The canonical build wrapper applies them to a checkout without them (`patches/luabind-*.patch`). |
| mimalloc | `v3.4.3` (`152fbf2634`) | Static allocator built from pinned source for each configuration. |
| SDL2 | `2.32.8` (`98d1f3a45a`) | Shared runtime and headers built from pinned source. |
| SSE2NEON | `3b70b3727` | Pinned upstream revision. |
| SSE2RVV | `f1ab91659` | Pinned upstream revision. |
| xrLuaFix | `e0fadfd9d1` | Lua marshal compatibility is applied by the canonical build wrapper. |
| zlib | `v1.3.2` (`da607da73`) | Built with warnings enabled and treated as errors. |

## LuaJIT

The engine runs upstream LuaJIT v2.1 with a short list of changes on top, each of them a separate
commit on the `dependencies/luajit` branch. `patches/luajit-dead-air.patch` is the same list as one
diff against the upstream revision named above, for a checkout that comes from upstream directly.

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
| `luaJIT_udata_nofinalize()`, marked userdata set aside | The atomic phase no longer walks every userdata alive in one go; see `LUA_RUNTIME.md`. |
| `luaJIT_udata_fastindex()` | The interpreter and the JIT look luabind instances' members up themselves instead of calling luabind's `__index` and `__newindex`; see `LUA_RUNTIME.md`. |
| `luaJIT_udata_instance()` | luabind tells its instances from other userdata in one call for every argument of a class type. |
| LuaJIT 2.0 bytecode in `lj_bcread.c` | Closures inside saves of the original game. |
| String IDs derived from content | Upstream hashes a table key by an ID handed out when its string is interned, so `pairs()` order depends on the history of the session. Scripts save state with one `pairs()` walk and load it with another, in another session. The ID is the unseeded LuaJIT 2.0 hash again, which also keeps the order existing saves were written in. |
| Casts at four sites | The LuaJIT target builds without a single warning at `/W3`. |
| Low-address arena | See below. |

Without `LJ_GC64` every GC object has to live below 2 GB, and stock LuaJIT asks the kernel for
that memory piecemeal, whenever a state grows. The engine maps its archives, more than 16 GB of
views, before the first state exists. Where Windows puts a view is a matter of ASLR policy: with
bottom-up randomization, the default, the views land far above 4 GB; with it switched off (a
common "gaming tweak", and the default of some stripped-down Windows builds) they are packed from
the lowest address up and the range below 2 GB is gone before LuaJIT gets any of it. The game then
died during device creation with dozens of `not enough memory` lines, or with `Cannot initialize
script virtual machine`, on a machine with plenty of free RAM.

LuaJIT therefore reserves its memory when the DLL is loaded, which the loader does before the
engine runs a single instruction: the largest free blocks below 2 GB, up to 1.5 GB, as address
space without commit charge. All states are served from that arena in 64 KB pages, the kernel is
the fallback behind it, and `luaJIT_lowmem()` reports the numbers. The engine prints them once at
startup and next to every Lua allocation failure:

```
* LuaJIT low memory: 1536 MB reserved in 1 region(s), 0 MB in use, peak 0 MB, 0 MB outside the arena
```

A line starting with `!` instead means that less than 512 MB could be reserved or that an
allocation failed; the numbers tell a starved process (`reserved` small) from scripts that really
used their memory up (`in use` close to `reserved`).

`tools\qa\luajit-lowmem\Run-LuaJitLowMemQa.ps1` takes the address space below 2 GB away from a
test process and runs a workload, an exhaustion and a two-thread case on top. With `-BaselineDll`
it also shows that a DLL without the arena fails under the same conditions, and that both DLLs
walk the tables of `table_order_fingerprint.lua` in the same order, which is the check to repeat
after every LuaJIT update. `tools\qa\luajit-lowmem\Run-LowMemEngineBoot.ps1 -Rig <clone>` boots a
QA clone with bottom-up ASLR switched off for the engine process alone and waits for a loaded
level; `qa_luajit_probe.script` adds a save for a second process to load.

## Vendored source and generated bindings

| Component | Version or revision | Notes |
| --- | --- | --- |
| parallel-hashmap | master `48f4c5fb0` | Swiss-table containers used by engine lookup structures. |
| Tracy | 0.13.1 | Client source only. |
| GLAD | 2.0.8 | Vendored under `sdk/include/glad`; compiled only by the OpenGL renderer target, which is removed from the build (sources retained, not built). |
| DirectXMesh | may2026 `8c6fdb1c` | Pinned `FlexibleVertexFormat.h` with the existing X-Ray integration retained. |
| NVAPI | `cd6918f6` | Pinned public SDK headers and x64 import library. |
| Khronos Vulkan-Headers | `v1.4.370` (`VK_HEADER_VERSION 370`, tag archive from https://github.com/KhronosGroup/Vulkan-Headers) | Plain files under `Externals/Vulkan-Headers` (`include/vulkan`, `include/vk_video`, `LICENSE.md`: Apache-2.0 / MIT): the C headers, unmodified, without the C++ bindings (`*.hpp`, `*.cppm`); the include directory of `xrVulkanCore`, published to every target that links it. SDL keeps its bundled copy for its own sources. |

## Built and packaged x64 libraries

| Component | Version | Notes |
| --- | --- | --- |
| OpenSSL | 4.0.1 | `libcrypto-4-x64.dll` replaces the OpenSSL 3 runtime. |
| libjpeg-turbo | 3.2.0 | Release and Debug static libraries include runtime SIMD dispatch. |
| OpenAL Soft | 1.25.2 package | The official package still reports 1.25.1 in its Windows version resource. |
| libogg | 1.3.6 (`06a5e026`) | Rebuilt with embedded debug information and the dynamic MSVC runtime. |
| libvorbis | 1.3.7 (`e3c9861f`) | Rebuilt with embedded debug information and the dynamic MSVC runtime. |
| libtheora | `28fd5ec7` | Pinned upstream revision, rebuilt with the dynamic MSVC runtime. |
| LZO | 2.10 | Packaged compatibility build using the dynamic MSVC runtime. |

## Compatibility-pinned components

These components cannot be replaced with an unrelated modern library without changing game behavior or removing supported features.

| Component | State | Reason |
| --- | --- | --- |
| ODE | X-Ray compatibility fork | Dead Air uses a heavily modified solver, collision layer, ABI, and OPCODE integration. ODE 0.16.6 is not a drop-in update. The fork is compiled with warnings treated as errors. |
| OPCODE | X-Ray compatibility fork | Coupled to the ODE and game collision ABI. It is compiled as part of the warning-clean solution. |
| NVIDIA Ansel | 1.6.490 | NVIDIA discontinued the standalone Ansel SDK. The last compatible SDK remains delay-loaded. |
| Discord Game SDK | packaged SDK snapshot | Discord discontinued public Game SDK distribution. The integration remains optional at runtime. |
| Diagnostic reports | Engine-native implementation | BugTrap was removed from the runtime. Dead Air: Refined now creates compact anonymous session and crash reports without an external crash-handler DLL. |
| DirectPlay and EAX headers | Windows legacy SDK interfaces | Compatibility declarations, not independently versioned runtime libraries. |

## Upscaler and frame generation SDKs

Added for 1.5.0 (DLSS, FSR and frame generation, see `DX12_RENDERER.md`). All three are plain
vendor drops under `Externals/`, not submodules; each folder's `README.md` records the source URL,
the SHA-256 of every file and how to update it, and `tools/qa/sdk/Run-SdkSmoke.ps1` checks all
three against the GPU of the machine after an update. The CMake targets live in
`cmake/XRay.Dependencies.cmake`, and `xray_stage_windows_runtime` copies the runtime DLLs next to
`xrEngine.exe`; every one of them is listed in `packaging/dead-air-x64/installer/runtime-files.txt`,
so the installer ships them and the uninstaller removes them.

| Component | Version | Location | Licence | Runtime files (package size) |
| --- | --- | --- | --- | --- |
| NVIDIA Streamline | 2.14.16 (release zip `streamline-sdk-v2.14.16.zip`, SHA-256 `32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b`) | `Externals/streamline` | MIT (`license.txt`, `3rd-party-licenses.md`) | `sl.interposer.dll`, `sl.common.dll`, `sl.pcl.dll`, `sl.reflex.dll`, `sl.dlss.dll`, `sl.dlss_g.dll`: 3,304,704 bytes |
| NVIDIA DLSS Super Resolution and Frame Generation (NGX) | 310.9.16, as bundled with Streamline 2.14.16 | `Externals/streamline/bin/x64` | NVIDIA RTX SDKs licence (`nvngx_dlss.license.txt`) | `nvngx_dlss.dll` 58,956,912 bytes, `nvngx_dlssg.dll` 7,506,544 bytes |
| NVIDIA Reflex | through `sl.reflex` / `sl.pcl` of Streamline 2.14.16 | `Externals/streamline` | Streamline MIT; Reflex SDK licence (`reflex.license.txt`) | included above |
| Universal MFG Unlocker | 1.7.3 (release zip `MFGUnlocker-v1.7.3.zip`, 5,365,303 bytes; `Externals/mfg-unlocker/README.md`) | `Externals/mfg-unlocker` | MIT (`license.txt`); the program data of Intel XeSS Frame Generation inside under Intel's terms (`NOTICE.md`); Dear ImGui, MinHook and Ultimate ASI Loader under theirs (`licenses/`) | `MFGUnlocker.dll` 15,880,704 bytes |
| AMD FSR SDK (ffx-api) | 2.4.0: upscaler 4.1.2 (FSR 4.1 / FSR 3.1.6 providers), frame generation 4.0.2 / swap chain 4.0.0, DX12 and Vulkan | `Externals/fidelityfx-sdk` | MIT section of `license.md` (every file taken is in its MIT list), `3rdpartynotice.md` | `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll`, `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll`, `amd_fidelityfx_framegeneration_vk.dll`: 160,364,640 bytes |
| FidelityFX-SDK-DX11 (FSR 3.1.2 upscaler, DX11 backend) | optiscaler fork, commit `9b04fa49a` + `fidelityfx-sdk-dx11-msvc.patch` | `Externals/fidelityfx-dx11` | MIT (AMD, `LICENSE.txt`); `md5.c` under the RSA Data Security MD5 licence | none: static libraries, about 3.4 MB inside the module that links them |
| Intel XeSS SDK (XeSS Super Resolution) | 3.0.2 (release zip, SHA-256 `88b8a373f30e33f3558a77a93e634f11b8132fc3047ea1a8edeead32b8471990`), XeSS-SR 2.0.2 | `Externals/xess` | Intel Simplified Software License (`LICENSE.txt`: binary redistribution unmodified), `third-party-programs.txt` | `libxess.dll` 77,795,704 bytes, `libxess_dx11.dll` 156,016 bytes |

The package grows by 308,037,416 bytes (293.8 MiB) of SDK DLLs, uncompressed, plus
`xrRender_R5.dll`, `xrRender_R6.dll` and the FSR 3.1 DX11 code inside `xrRender_R4.dll`.

CMake targets: `NVIDIA::Streamline` (headers, `sl.interposer.lib` delay-loaded),
`NVIDIA::StreamlineHeaders` (headers only, for `LoadLibrary` + `GetProcAddress`), `AMD::FidelityFXAPI`
(headers only; the loader DLL is loaded at runtime), `AMD::FidelityFXLoader` (headers plus the
delay-loaded loader import library, for the `ffx::` C++ helpers), `AMD::FidelityFXDX11` (the two
FSR 3.1 DX11 static libraries and their headers, `/MD` for Release/Mixed/ReleaseMasterGold and
`/MDd` for Debug).

The licence texts of these libraries travel with the game: CMake joins them into `ThirdPartyLicenses.txt`, which
ships beside the executable. A library added here is added to that list (`cmake/XRay.Dependencies.cmake`).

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
  NVIDIA GPUs only; the game offers it only where Streamline reports support.
- Only the production binaries are shipped; `bin/x64/development` of Streamline is never vendored.

The AMD binaries are redistributed under the MIT terms of `license.md`, whose notice goes into the
third-party notices; the SDK's `Kits/FidelityFX/docs/getting-started/naming-guidelines.md` is the
reference for how the menu names FSR. The FSR 3.1 DX11
libraries carry the AMD MIT notice and the RSA MD5 attribution (`Externals/fidelityfx-dx11/README.md`).

Two build facts other code relies on: `ffx_framegeneration.h` (FSR SDK 2.4.0) and the FSR 3.1 DX11
host headers both define `FfxFrameGenerationConfig`, so they never share a translation unit; and
Streamline's `sl_security.h` defines non-inline functions, so exactly one translation unit per
module includes it.

## DirectX 12 shader compiler and DirectStorage

Added with the DirectX 12 features (`docs/dead-air/dx12-features/PLAN.md`): Shader Model 6 engine
shaders, ray tracing and mesh shaders need the DirectX Shader Compiler; texture and geometry loads go
through DirectStorage. Both are plain vendor drops under `Externals/`, not submodules; each folder's
`README.md` records the source, the SHA-256 of the archive and of every file, and what was left out.
Only `xrRender_R5.dll` loads them, by absolute path from the executable's directory, so a machine
without them runs DirectX 12 with FXC shaders and the classic texture loader.

| Component | Version | Location | Licence | Runtime files (package size) |
| --- | --- | --- | --- | --- |
| Microsoft DirectX Shader Compiler | 1.10.2611 (release zip `dxc_2026_11_26.zip`, SHA-256 `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113`), file version 1.10.2611.19 | `Externals/dxc` | `dxcompiler.dll`: NCSA (`LICENSE-LLVM.txt`) and MIT (`LICENCE-MIT.txt`); `dxil.dll`: Microsoft Software License Terms (`LICENSE-MS.txt`) | `dxcompiler.dll` 22,462,304 bytes, `dxil.dll` 2,070,824 bytes |
| Microsoft DirectStorage | 1.3.0 (NuGet `Microsoft.Direct3D.DirectStorage`, SHA-256 `8ab6c1082537565388b79050d94fdd7f5f437cd0f1d909e7b19f786042b97177`), file version 1.3.2506.2501 | `Externals/DirectStorage` | binaries: Microsoft Software License Terms, DirectStorage SDK (`LICENSE.txt`), third-party notices `NOTICES.txt`; headers: MIT (`LICENSE-CODE.txt`) | `dstorage.dll` 206,904 bytes, `dstoragecore.dll` 1,482,784 bytes |

The package grows by 26,222,816 bytes (25.0 MiB) uncompressed. CMake: `XRAY_DXC_RUNTIME_FILES`,
`XRAY_DSTORAGE_RUNTIME_FILES` (staged by `xray_stage_windows_runtime`) and
`Microsoft::DirectStorageHeaders` (headers only; the renderer resolves `DStorageGetFactory` and
`DStorageSetConfiguration1` itself). The DXC headers (`dxcapi.h`, `d3d12shader.h`) come from the
Windows SDK 10.0.26100, whose interfaces match this release.

Obligations that come with the Microsoft binaries (`Externals/dxc/LICENSE-MS.txt`,
`Externals/DirectStorage/LICENSE.txt`), recorded here like the NVIDIA ones because the installer has
no licence page:

- They are redistributed only as object code inside the game, unmodified and with their Microsoft
  Authenticode signature (the D3D12 runtime accepts DXIL only when `dxil.dll` signed it), as part of
  an application that adds significant primary functionality to them.
- Distributors and end users must agree to terms that protect them and Microsoft at least as much
  as Microsoft's own terms: whoever redistributes the game passes those terms on for these files,
  which are not covered by this repository's open-source licence.
- No Microsoft trademark or trade dress is used in a way that suggests the game comes from or is
  endorsed by Microsoft; the Video row names DirectStorage only descriptively.
- `NOTICES.txt` (the third-party notices of the DirectStorage runtime) travels with the binaries into
  the game's third-party notices.
- DirectStorage telemetry is switched off by configuration (`DSTORAGE_CONFIGURATION1`) before the
  factory is created.

## Content system components

The content asset system adds one first-party static library, two Windows system libraries and two build-time tools. The library is written against the standard library alone, because the same translation units have to run in three places: inside `xrCore` before the engine exists, inside `xrGame`, and inside the standalone updater, which is compiled straight from the sources rather than linked against a CMake artefact. One implementation, three linkers, and no second parser to drift away from the first.

| Component | Kind | Notes |
| --- | --- | --- |
| `xrContentSync` | In-repo static library | `src/xrContentSync`. Manifest format, SHA-256, the state files, and the resolve/fetch/commit pipeline. No dependency on `xrCore` and no engine types. `xrCore`, `xrGame` and `xr_3da` link the CMake target; `build_dead_air_x64_installer.ps1` compiles the same `.cpp` files into `DeadAirUpdater.exe`, which is byte-copied to `DeadAirContent.exe` so the installer's fetcher and the updater can never drift apart. |
| `bcrypt` | Windows system library | SHA-256 provider for `ContentHash.cpp`. `xrCore` already linked it for the diagnostic reports, so the CMake entry predates the content system; the updater link line names `bcrypt.lib` explicitly, and `ContentHash.cpp` carries its own `#pragma comment(lib, "bcrypt.lib")` for consumers CMake does not name. |
| `winhttp` | Windows system library | HTTP transport for `ContentDownload.cpp`. It appears in no `CMakeLists.txt`: the engine picks it up through `#pragma comment(lib, "winhttp.lib")` in that file, and the updater link line names `winhttp.lib` directly. Only consumers that actually reference the downloader pull it in, which is why `xrCore` does not need it. |
| `converter.exe` (AXRToolset) | External build-time tool | Unpacks `.xdb0`: reads back and checks every archive `GrizzlyPack.exe` writes. Used by `dead_air_x64_content_bundles.ps1` and by the compatibility archive script; `-ConverterPath` overrides the default `D:\Games\Dead Air\tools\AXRToolset\bin\converter.exe`. Not redistributed and not needed to build or run the engine, only to build archives. |
| `GrizzlyPack.exe` | Build-time tool from repo source | Packs a tree into an `.xdb0` archive and compresses the kinds `[compress]` of `groups.ltx` names. `src/utils/GrizzlyPack/GrizzlyPack.cpp`, linked against `xrCore` (the index record, the checksum, the index coder and the decompressor are the engine's own) and the LZO library the engine already links, produced by the normal engine build into `bin\x64\<configuration>\GrizzlyPack.exe`. `New-XdbArchive` runs it for the content bundles and the compatibility archive and refuses to start without it. It never ships. |
| `GrizzlyDelta.exe` | Build-time tool from repo source | Cuts the chunk map (`<bundle>.chunks`) published beside every content bundle. An ordinary CMake target rather than a packaging-script helper: `src/utils/GrizzlyDelta/GrizzlyDelta.cpp`, linked against `xrContentSync` (for the one chunker the clients share) and `bcrypt`, produced by the normal engine build (`tools\build\build_x64.ps1`) into `bin\x64\<configuration>\GrizzlyDelta.exe`. `dead_air_x64_content_bundles.ps1` runs it for every bundle and finds it through `-DeltaTool`, which defaults to `bin\x64\Release\GrizzlyDelta.exe` and refuses the run outright when nothing is there. It is a build-side tool only: rebuilding a bundle from its map is `xrContentSync`'s job on the client. |

A rebuild from a chunk map is an optimisation on top of the bundle format, never a substitute for it: a bundle without a map is downloaded whole, and a rebuilt bundle is accepted only when its hash matches the manifest.

## Build policy

- CMake presets and Ninja Multi-Config are the only supported build pipeline.
- Debug, Mixed, Release, and ReleaseMasterGold builds use the same source graph.
- Engine sources use warnings-as-errors.
- Third-party libraries are rebuilt with the dynamic MSVC runtime where the engine owns their allocation boundary.
- Local compatibility changes are kept as explicit commits or small project-level patches.
- Temporary downloads remain outside tracked source. Bootstrapped local tools
  live under ignored `tools/third_party`; build and package output lives under
  ignored `build` and `artifacts`.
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
