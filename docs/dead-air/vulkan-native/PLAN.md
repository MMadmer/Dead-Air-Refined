# Vulkan-native renderer: work plan

The tasks that take the Vulkan renderer from `INVENTORY.md` to `ARCHITECTURE.md`, who does each
and how it is accepted. A task card is the whole brief of its worker: nothing else is assumed
known. The architect (the main session) hands the cards out, owns the builds between waves,
runs the game, reviews every result against its card and finishes what a worker left.

## 0. Rules for every task

1. **Scope.** Change only the files your card owns. A file outside it that must change is named
   in your report with the exact change, not edited. Do not start other agents or workflows.
2. **Language and style.** Code, comments, documents and tool output are formal English.
   Comments only where the reason is not obvious, above the line, short. Pointers are tested by
   implicit conversion to `bool`. The local style of the file wins. A new source file starts with
   the two-line Grizzly/MIT header the neighbouring files carry. No commented-out code, no
   `TODO`, no file backups, nothing marked temporary left behind.
3. **Compiling.** Check a file with
   `pwsh -NoProfile -File tools\build\Check-Compile.ps1 -File <path> [-Template <a file of the same target>] [-Define NAME ...] [-Remove NAME ...]`.
   A full build is `pwsh -NoProfile -File tools\build\build_x64.ps1 -Configuration Release` and
   only the task that holds the **build slot** runs it. Never call `cmake --build` or `ninja`
   directly: the link has no Visual Studio environment there and ninja deletes the modules it
   failed to link.
4. **The game is not started** by a task unless its card says so. The architect runs the stand.
5. **Git.** No commit, no push, no branch, no stash, no checkout of a file you did not change.
6. **Places.** Scratch files go to `D:\Games\Dead Air\_work\vulkan-native\<task id>\` (create
   it); nothing is created at a drive root; nothing in `D:\Games\Dead Air` outside `_work` and
   nothing in `D:\Games\OriginDeadAir` is touched. Remove your scratch when you finish, but for
   what your report points at.
7. **Dependencies.** A new third-party source is permissively licensed (MIT, BSD, zlib, public
   domain, Apache-2.0), vendored as plain files under `Externals/<name>/` with its licence
   file, and named in your report (the architect adds it to `docs/dead-air/DEPENDENCIES.md`).
8. **Shell.** The working directory drifts between commands: use absolute paths. Keep tool
   output short (filter it); never print whole files or logs.
9. **Report**, at most 40 lines: files changed or created; what is proven and by which command;
   what is not proven; every deviation from the card and why; open risks. No raw logs.
10. **Unknowns.** Where the card and the code disagree, the code is the fact: follow the card's
    goal, say what differed. Do not ask questions; decide and report.

## 1. Roles

| Role | Model | Does |
|---|---|---|
| Architect | Fable (main session) | the documents, the hand-out, every full build between waves, the stand, the gates, review, the critical fixes, commits, the deploy |
| Engineer | Opus | tasks that change how something works: the fork tool, the interface, shaders, the presenter, every speed task |
| Mechanic | Sonnet | tasks whose result a tool proves: image and math libraries, mechanical replacements |
| Critic | Fable, once | one full pass over the finished work (card C1) |

## 2. Order

Only one task at a time edits files that an existing build target compiles **and** holds the
build slot. Tasks that create new files only run beside it. Tasks of one wave whose owned files
are disjoint run together without the build slot; the architect builds when all have reported.

| Wave | Tasks | Build slot | Ends with |
|---|---|---|---|
| T0 | P0 (frame anatomy) beside S1, I1, M0 (new files only) | architect, after P0 | a frame table, commit |
| T1 | F1 (the fork) beside S1, I1, M0 | F1 | gates 5; commit |
| T2 | A1 (the interface) | A1 | gates 1 (with allow-list), 5; commit |
| T3 | S2, I2, M1, E1 (disjoint files) | architect, after all | gates 1-5, 7, 8; commit |
| T4 | P1...P4 as the frame table orders them (disjoint files) | architect | gate 6 after each; commits |
| T5 | B1, then B2 (serial) | each in turn | gates 5, 6; commits |
| T6 | C1, the fixes, every gate, the deploy | architect | the release state of 1.7.0 |

## 3. Task cards

### P0. Frame anatomy (Engineer)

**Goal.** Every millisecond of the reference frame on the graphics card has a name.

**Owns.** `src/Layers/xrRenderDX11/dx11GpuTimers.h`, `dx11GpuTimers.cpp`, the line that prints
`[gpu]` in `src/Layers/xrRender/xrRender_console.cpp`, and one-line `dx11GpuTimerScope` insertions
in the render phases of `src/Layers/xrRenderPC_R4`, `src/Layers/xrRender_R2`, `src/Layers/xrRender`.

**Context.** `r__gpu_log <frames>` prints `[gpu] frame=... scene= sun= lights= clouds= march=
combine= (ao= forward= bloom= aa= post=) ripple= join= vrs= gd= grass= grass_gen=`. On the
reference scene these sum to 22.4 ms of a 30 ms frame. Timers are slots of `dx11GpuTimers`
(`Begin`/`End`, scope class `dx11GpuTimerScope`), read back frames later; the same code serves
all three renderers.

**Steps.**
1. Read how slots nest and how `frame` is taken. If slots cannot nest, add nesting (a child is
   inside its parent; the log prints parents and children apart).
2. Walk one frame from the first call of the render to the present and give every stretch a slot:
   shadow maps of the sun per cascade (rendering apart from accumulation), shadow maps of local
   lights, the geometry buffer split into opaque, alpha-tested vegetation, details, the HUD
   model; wallmarks; sky; the forward part split into water, particles, glass; the light
   volumes; each full-screen pass of the combine and the post chain; upscaler or anti-aliasing;
   the user interface; ray tracing (acceleration structure builds, each traced pass) where it is
   on; the copy or blit to the back buffer.
3. Print the result as at most six lines per sample, grouped (`[gpu] ...`, `[gpu.sun] ...`,
   `[gpu.scene] ...`, `[gpu.combine] ...`, `[gpu.rt] ...`, `[gpu.rest] ...`), each value in
   milliseconds with three decimals, plus `named=<percent of frame>`.
4. Keep the cost of the timers themselves out of the picture: a slot costs two timestamp writes;
   more than 96 slots is a design error.

**Accept.** Every changed file passes `Check-Compile.ps1` for the three targets it belongs to
(templates: any file of `xrRenderPC_R4`, with `-Define XR_VULKAN -Define XR_NATIVE` for the
Vulkan build). The existing names of the `[gpu]` line keep their meaning (other tools read
them). No timer runs when `r__gpu_log` is 0.

### S1. Shader front and reflection (Engineer; new files only)

**Goal.** A library that turns HLSL into SPIR-V and tells the renderer all it needs of a shader
from the SPIR-V alone, plus the tool that converts the shipped pack and proves the reflection.

**Owns (creates).** `src/Layers/Vulkan/Shader/*` (`gvk_shader.h` the interface,
`gvk_shader_compile.cpp` the DXC front, `gvk_spirv_reflect.h/.cpp`, `gvk_shader_container.h/.cpp`,
`CMakeLists.txt` for a static target `xrVulkanShader` that is **not yet added** to the parent
build), `tools/vulkan_native/pack_convert/*` (a console tool with its own `CMakeLists.txt`,
not yet added to the parent build either), `docs/dead-air/vulkan-native/SHADERS.md`.

**Reads.** `ARCHITECTURE.md` section 6; `src/Layers/xrRenderVK/vk_spirv.cpp` (the present
container, DXC arguments, the SPIR-V reader and the renumbering), `vk_api.h` (the shader part),
`src/Layers/xrRenderPC_R4/da_dxc.cpp` and `da_dxc.h` (argument lists, caches),
`src/Layers/xrRenderDX12/d12_dxc.cpp` and `d12_api.h` (the DXC service used today),
`src/Layers/xrRenderPC_R4/r4_shaders.cpp`, `src/Layers/xrRender/SH_Constant*`, `R_constants*`
(what the constant tables take from the Direct3D reflection),
`tools/package/build_shader_pack.ps1` (the pack).

**Steps.**
1. Write down in `SHADERS.md` every fact the render code takes from the Direct3D reflection
   today (per call: which interface method, which fields, where they go). This list is the
   contract of the reflection.
2. `gvk_spirv_reflect`: from a SPIR-V module produce resources (name, class b/t/s/u, register,
   set, dimension, array size, sampled type), constant buffers (name, size, members with name,
   offset, size, class, type, rows, columns, elements, and nested structure members flattened
   the way the constant tables expect), stage inputs and outputs with semantic names and
   indices, the compute group size, the abilities the module declares. No external library:
   the reader of `vk_spirv.cpp` is the starting point.
3. `gvk_shader_compile`: DXC through `dxcapi.h` in this one file, `dxcompiler.dll` loaded on the
   first compile. Arguments: the present ones, minus the DXIL twin, with the register classes
   shifted apart and every binding preserved; the module's bindings are then assigned by the
   library itself as the class base plus the register (`SHADERS.md` section 2: DXC's automatic
   shift follows no class order and is not used), so no renumbering pass is needed at run time.
   Prove on ten shaders of different kinds that the module's bindings equal what the present
   renumbering produces; if DXC's automatic registers differ from the DXIL twin's, that is fine
   as long as the reflection reports what the module holds.
4. Container v2 (`gvk_shader_container`): header with version, stage, entry point, the
   reflection block, the SPIR-V; reading is one pass with bounds checks; a damaged container
   is refused, never trusted.
5. `pack_convert`: reads the present pack of the Vulkan renderer (containers with a DXIL twin,
   SPIR-V and registers), writes the pack in container v2 without compiling. For every shader
   it compares the project's reflection of the stored SPIR-V with the reflection of the DXIL
   twin (read through DXC's reflection interface; the tool may use it, the renderer may not)
   and prints every difference by shader name. Options: `--in`, `--out`, `--check-only`,
   `--jobs`.
6. Run the tool with `--check-only` over the shipped pack
   (`packaging\dead-air-x64\compatibility` and the live cache under
   `D:\Games\Dead Air\appdata\shaders_cache\r6_spirv` are places to look; find the pack the
   build script writes). Fix the reader until no shader differs, or list in the report each
   class of difference that is a property of the old path (for example a resource the DXIL
   keeps and the SPIR-V drops) with its count.

**Accept.** The library's files pass `Check-Compile.ps1` (template: `vk_spirv.cpp`). The tool
builds stand-alone in your scratch folder with its own CMake configure (Visual Studio
environment through `tools\build\build_x64.ps1` is not needed for a stand-alone configure: use
`cmake -G "Visual Studio 17 2022"` there, or whatever generator the machine has) and its
`--check-only` run ends with zero unexplained differences. `SHADERS.md` holds the contract, the
container layout and the DXC arguments.

### I1. Image library (Mechanic; new files only)

**Goal.** What the Vulkan renderer needs of DirectXTex and WIC, without them.

**Owns (creates).** `src/Layers/Vulkan/Image/*` (`gvk_image.h` the interface, `gvk_dds.cpp`,
`gvk_mips.cpp`, `gvk_bc.cpp`, `gvk_image_write.cpp`, `CMakeLists.txt` for a static target
`xrVulkanImage`, not yet added to the parent build), `tools/vulkan_native/image_check/*`
(a console tool, stand-alone CMake), vendored encoders under `Externals/`,
`docs/dead-air/vulkan-native/IMAGES.md`.

**Reads.** `ARCHITECTURE.md` section 7; the five files that call DirectXTex today:
`src/Layers/xrRenderDX11/dx11Texture.cpp`, `dx11r_screenshot.cpp`,
`src/Layers/xrRenderPC_R4/da_trees_bake.cpp`, `r4_rendertarget_build_textures.cpp`,
`r4_rendertarget_phase_cloud_map.cpp`.

**Steps.**
1. List in `IMAGES.md` every DirectXTex and WIC call of the five files with its arguments and
   what the result is used for. The library offers exactly these services, no more.
2. DDS reader: legacy header and DX10 extension, 2D, cube, volume, arrays, mip chains, every
   pixel format found in the game's textures (walk
   `D:\Games\Dead Air\DeadAir-x64\packaging\dead-air-x64\compatibility\gamedata\textures` and
   any unpacked texture tree you find under the repository; read-only). It describes a file in
   place: format (as an enumeration of the library, declared in `gvk_image.h`, with a comment
   that the interface task maps it to `gvk::Format`), dimensions, mip count, array size, and
   per subresource an offset and pitches into the caller's memory. Truncated and malformed
   files are refused with a reason. The loader's skip of top mips (texture quality) is a
   parameter.
3. Mip generation and format conversion: only the filters and conversions the five files ask
   for, giving the same result as DirectXTex with those flags (within one unit in the last
   place of an 8-bit channel).
4. Block compression: only the formats the bakes write. Use a vendored permissively licensed
   encoder (rule 7); wrap it, do not rewrite it.
5. Writers: JPG, PNG, TGA, DDS as the screenshot and capture code writes them today (vendored
   single-file writer allowed).
6. `image_check`: links the library and DirectXTex (the tool may), walks a texture tree and
   compares the description of every DDS; compares mips and conversions on a sample of fifty
   files of different formats; prints differences by file.

**Accept.** Library files pass `Check-Compile.ps1` (template: `src/Layers/xrRenderVK/vk_infra.cpp`).
`image_check` over the game's texture tree reports no difference of description and no mip or
conversion difference above the tolerance. `IMAGES.md` holds the call list and the interface.

### M0. Four-wide math (Mechanic; new files only)

**Goal.** A header of the project that offers the DirectXMath functions the renderer uses,
with the same results.

**Owns (creates).** `src/Layers/Vulkan/Core/gvk_simd.h`, `tools/vulkan_native/simd_check/*`
(stand-alone console tool), `docs/dead-air/vulkan-native/MATH.md`.

**Reads.** `INVENTORY.md` section 5; the eleven files with DirectXMath calls (find them with
`rg -l "XM[A-Z]|DirectX::" src/Layers/xrRender src/Layers/xrRender_R2 src/Layers/xrRenderPC_R4 src/Layers/xrRenderDX11`).

**Steps.**
1. List in `MATH.md` every DirectXMath type, function, constant and macro the eleven files
   use, with the count of uses.
2. `gvk_simd.h`: namespace `gvk::simd`, SSE2 baseline with SSE4.1 and FMA paths only where the
   build already enables them; the same argument conventions and the same results as the
   DirectXMath functions listed (matrices row-major, row vectors, left-handed projections,
   the same handling of w). Names: `XMVECTOR` -> `Vec4`, `XMMATRIX` -> `Mat4`,
   `XMFLOAT3/4/4X4` -> `Float3/Float4/Float4x4`, `XMVectorAdd` -> `Add`, `XMMatrixMultiply` ->
   `Mul`, and so on by one rule written at the top of `MATH.md`; the full table is in `MATH.md`
   as two columns, ready for a rename script.
3. `simd_check`: for every function of the table, a million random inputs (special values
   included), result compared with DirectXMath bit for bit; where an exact match is impossible
   by design say why and hold it to one unit in the last place.

**Accept.** `simd_check` passes. The header compiles alone under `Check-Compile.ps1` through a
one-line test source in your scratch folder (template: `src/Layers/xrRenderVK/vk_infra.cpp`).

### F1. The fork (Engineer; build slot)

**Goal.** `xrRender_R6.dll` is built from `src/Layers/Vulkan`, the shared tree is free of Vulkan
branches, and all three renderers build.

**Owns.** `tools/vulkan_native/fork_tree.py`, `tools/vulkan_native/strip_shared_tree.py`,
everything under `src/Layers/Vulkan` except `Shader/`, `Image/` and `Core/gvk_simd.h` (other
tasks create those), `src/Layers/CMakeLists.txt` (or whichever file adds the render targets),
`src/Layers/xrRenderPC_R6` (removed), the shared tree for the strip only.

**Reads.** `ARCHITECTURE.md` sections 3 and 4; `INVENTORY.md` sections 1, 2, 7;
`src/Layers/xrRenderPC_R6/CMakeLists.txt`; `src/Layers/xrRenderPC_R4/sources.cmake`.

**Steps.**
1. `fork_tree.py --rev <commit> --out src/Layers/Vulkan` (deterministic; reads sources from the
   commit with `git show`, so it can be run again): takes the files `xrRenderPC_R6` compiles and
   every header they reach inside the five render directories; maps `xrRender` -> `Render`,
   `xrRender_R2` -> `Deferred/Base`, `xrRenderPC_R4` -> `Deferred`, `xrRenderDX11` -> `Backend`,
   `xrRenderPC_R6` -> `Module`; rewrites every `#include` that names a moved file (quoted
   relative paths and `Layers/...` paths alike); keeps file names.
2. In the same pass evaluate preprocessor conditions with `USE_DX11`, `XR_VULKAN`, `XR_NATIVE`
   defined, `RENDER` equal to `R_R4`, and `USE_OGL`, `USE_DX9`, `USE_DX10`, `XR_D3D12`,
   `XR_D3D11` undefined: a branch that is decided is resolved and its directives removed; a
   condition that names anything else stays as written; `#if 0` and `#if 1` are left alone.
   Handle `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, nesting, `defined(X)` and `defined X`,
   `!`, `&&`, `||`, parentheses, comparisons of `RENDER`, line continuations, directives inside
   inactive regions. The script prints every condition it left and why.
3. `src/Layers/Vulkan/CMakeLists.txt`: target `xrRenderPC_R6` with the forked sources, output
   name `xrRender_R6`, the present link list, and only those of the three definitions that a
   header outside the tree still tests (search `src` outside `src/Layers/Vulkan` for them and
   list what you found). The layer `src/Layers/xrRenderVK` stays where it is in this task.
4. `strip_shared_tree.py`: over the shared tree, resolve every condition that names
   `XR_VULKAN` with it undefined (nothing else changes); files that become empty leave
   `sources.cmake` and the disk; `xrRenderPC_R6` goes. `xrRender_R4` and `xrRender_R5` must
   compile to the same code: compare the object files of five representative translation units
   before and after (sizes and the disassembly's instruction count are enough).
5. Full build. Fix what the fork broke by improving the script, not by editing its output;
   where a hand edit is unavoidable it goes into a patch list the script applies
   (`tools/vulkan_native/fork_fixups/`), so the fork stays reproducible.

**Accept.** The full build passes and writes the three renderer modules. Running `fork_tree.py`
again at the same commit changes nothing. In `src/Layers/Vulkan` no directive names `USE_OGL`,
`USE_DX9`, `XR_D3D12`, `XR_VULKAN`, `XR_NATIVE` or `USE_DX11` (but those kept for outside
headers, listed). The shared tree has no `XR_VULKAN`. Report: file and line counts of the new
tree, conditions left, fix-ups.

### A1. The interface (Engineer; build slot)

**Goal.** Step A of `ARCHITECTURE.md` section 5.2: the Vulkan tree and its core name no
Direct3D or DXGI type; behaviour is unchanged.

**Owns.** `src/Layers/Vulkan/**` but `Shader/`, `Image/`, `Core/gvk_simd.h`;
`src/Layers/xrRenderVK` (moved to `src/Layers/Vulkan/Core` by `git mv`); `tools/vulkan_native/names.json`,
`rename_api.py`; the CMake files of the two targets.

**Reads.** `ARCHITECTURE.md` section 5; `INVENTORY.md` sections 3, 4, 6;
`src/Layers/xrRenderVK/vk_layer.h`, `vk_api.h`.

**Steps.**
1. `names.json`: every DirectX name found in the tree and the core (interfaces, structures,
   enumeration types, enumerators, constants, formats, the aliases of `CommonTypes.h`, the
   Direct3D 9 vertex vocabulary, the Direct3D 12 shading-rate constants of `da_vrs.cpp`) with
   its kind and its `gvk` name by the rules of section 5.2. Collisions and names the rule makes
   ugly are settled by hand in an `overrides` block.
2. Headers in `Core/`: `gvk_types.h`, `gvk_format.h`, `gvk_vertex.h`, `gvk.h`, `gvk_native.h`.
   Values and layouts are the ones the code relies on today (take them from the Windows SDK
   headers once; afterwards no SDK graphics header is included anywhere in the two targets).
   `gvk.h` declares each interface with exactly the methods the tree calls (`INVENTORY.md`
   section 3.1), in the order of the present vtables where that helps the diff.
3. `rename_api.py`: token-aware (identifiers only; string literals untouched; comments are
   renamed too), applies `names.json` to the tree and the core, reports every identifier that
   matches a DirectX pattern and is not in the table.
4. The core: classes derive from the `gvk` interfaces; `IUnknown`, `QueryInterface`, interface
   identifiers and private data go (`gvk::Object` with `AddRef`/`Release`); methods the renderer
   never calls go; DXGI factory, adapter and output objects become `gvk` adapter enumeration
   over Vulkan physical devices and the Win32 display API; namespace `xrvk` -> `gvk::impl`
   for the implementation and `gvk` for what `vk_api.h` declared; `xrnative` wrappers call
   `gvk` directly and `Backend/dx11Native.h` goes.
5. The tree: every `QueryInterface`, `__uuidof` and `IID_*` site rewritten to a typed accessor;
   `CommonTypes.h` removed; includes of `d3d9.h`, `d3d11*.h`, `dxgi*.h`, `d3dcompiler.h`,
   `TracyD3D11.hpp` removed from the precompiled header and everywhere else (Tracy's GPU zones
   use its Vulkan header or are dropped where they have no Vulkan form).
6. File names: `dx11*` and `dx10*` files of `Backend/` and `Render/` are renamed to neutral
   names (`git mv`, table in the report), classes `dx11*` likewise through `names.json`.
7. Not in this task and allowed to stay until T3 (the allow-list): calls into DirectXTex,
   DirectXMath, `xrd3d12::`, `d3dcompiler`, WIC, NVAPI. Isolate each behind the smallest set of
   includes so the later tasks replace them in place.

**Accept.** Full build passes. Gate 1 passes with the allow-list of step 7 (name it exactly in
the report). The core links neither `dxguid` nor `dxgi`. `rename_api.py` run again changes
nothing. Report the size of the public headers and every hand-written rewrite by kind and count.

### S2. Shaders into the tree (Engineer; after A1)

**Owns.** In `src/Layers/Vulkan`: the shader manager and constant table files of `Render/`
(`SH_*`, `R_constants*`, `ResourceManager_Resources.cpp`, `ShaderResourceTraits.h`), `Deferred/da_dxc.*`,
`Deferred/r4_shaders.cpp`, `Core/vk_spirv.cpp` and the shader part of the core's device and
pipeline files, the CMake files (adds `xrVulkanShader`), `tools/package/build_shader_pack.ps1`
(the Vulkan pack only).

**Goal.** The renderer compiles and reflects through `Shader/` only: `xrD3D12`, `d3dcompiler`
and every reflection interface of Direct3D leave the module; the pack is read in container v2
(converted by `pack_convert`), the cache directory is new, an old cache is ignored and removed.

**Accept.** Gates 1-3 for the shader names; `Check-Compile.ps1` for every changed file; the
converted pack loads (the architect runs gate 5).

### I2. Images into the tree (Mechanic; after A1)

**Owns.** In `src/Layers/Vulkan`: the texture loader of `Backend/` (was `dx11Texture.cpp`), the
screenshot file, `Deferred/da_trees_bake.cpp`, `r4_rendertarget_build_textures.cpp`,
`r4_rendertarget_phase_cloud_map.cpp`; CMake (adds `xrVulkanImage`, drops DirectXTex).

**Goal.** The five files use `Image/` only; DirectXTex and WIC leave the module. A texture is
uploaded from the mapped file without an intermediate copy of its pixels.

**Accept.** Gates 1-3 for DirectXTex and WIC names; `Check-Compile.ps1` for the five files.

### M1. Math and small dependencies into the tree (Mechanic; after A1)

**Owns.** In `src/Layers/Vulkan`: the eleven files of `MATH.md` except those I2 and S2 own (a
file on two lists goes to the other task, which applies the rename table there itself);
`Backend/` capability files that call NVAPI; `Deferred/da_streamline.cpp`; CMake link lists.

**Goal.** DirectXMath renamed to `gvk::simd` by the table of `MATH.md`; NVAPI calls replaced by
what the core reports (`Caps`: vendor, driver version, device name; add fields to the core's
public capability structure where missing and say so); AGS, DirectStorage headers, DirectXMath
and NVAPI leave the link line.

**Accept.** Gates 1-3 for these names; `Check-Compile.ps1` for every changed file.

### E1. Splash and loading presenter (Engineer; after A1)

**Owns.** `src/xrEngine/grizzly_splash.*`, `da_loading_presenter.*`, the engine files that call
them (`device.cpp`, `IGame_Persistent.cpp`, `xr_ioc_cmd.cpp`, `Render.h`, `ILoadingScreen.h` as
needed), a new `src/Layers/Vulkan/Core/gvk_loading.*`, the submit-thread hook it needs in the
core, `src/Layers/Vulkan/Render/da_ui_picture.cpp`.

**Goal.** `ARCHITECTURE.md` section 9. First establish what the Vulkan renderer does today for
a module's loading and menu screens (layers: picture, animated picture, video, shader, HTML;
`docs/dead-air/MODDING.md`, "Screens and music") and for the splash; then: the splash needs no
graphics device; the presenter's Direct3D 11 code becomes one backend behind an interface, used
by the frozen renderers; the Vulkan backend composes the same layers in the core. Video frames
come from Media Foundation as system-memory samples; a layer's pixel shader is compiled through
`Shader/` (after S2; until then behind the interface S1 documents).

Two more parts of section 9, found by gate 4 on 2026-12-08:

- Renderer modules on demand: the engine's program imports the three renderer modules, so all
  of them are in the process whatever the choice. They become delay-loaded (or loaded by name),
  `CEngineAPI::CreateRendererList` / `SelectRenderer` test the module of the mode asked for
  first and load another only for the fallback; the options' list offers the modes of a module
  that was not loaded by name. Owns `src/xrEngine/EngineAPI.*` and the program's entry file and
  CMake lines that import the modules.
- The crash report's memory figures: `xrCore/Debug/CrashReport.cpp` `query_gpu_memory` asks a
  provider the renderer registered; the DXGI query stays as the path without one. The Vulkan
  provider reads figures the core keeps current (the memory budget extension), safe to read
  from a crashed process (plain atomics, no lock, no Vulkan call).

**Accept.** `Check-Compile.ps1` for every changed file; with the renderer set to Vulkan no code
path reaches `D3D11CreateDevice` or loads a frozen renderer's module (show the call graph
argument in the report). The architect runs gates 4 and 5 and one loading screen of each layer
kind.

### P1...P4. Speed (Engineer each; after T3; one wave, files disjoint, no builds by the agents)

The design is `PERF_DESIGN.md`; each card implements proposals of its section 9 table exactly as
their section describes them, and nothing else. Common rules:

- The shader sources are `packaging/dead-air-x64/compatibility/gamedata/shaders/r3`. A shader change that only the Vulkan renderer may see is guarded by the macro the Vulkan
  compile defines (`GRIZZLY_VULKAN`, which `da_dxc.cpp` gives every shader of the Vulkan renderer; where `PERF_DESIGN.md` and the first plan say `GVK` they mean it), so the frozen renderers' shaders and packs stay byte-identical. A new
  shader file is named in the card. Shaders are checked with
  `python tools\qa\Check-DxcShaders.py --filter <name> --spirv`, C++ files with `Check-Compile.ps1`.
- The picture does not change. Every proposal says why; the agent states in its report, per
  proposal, the argument for its own implementation and the cases it could not argue.
- For the length of the wave every proposal sat behind its bit of a command-line switch
  (`-gvk_off <hexadecimal mask>`; a console variable would have been read after the shader
  cache's tag was made), so the architect measured each proposal alone on the reference scene.
  The wave is closed: the switch, its header and its macros are removed, the proposals that
  returned time run always, and a proposal that returned nothing went with its code. What is
  left of the old paths is what a device or a missing resource still needs: the clouds' march
  under MSAA, the fire without a scissor, the fluid's simulation in pixel shaders, the
  four-channel Jacobi, the stock sun passes, the depth pyramid level by level, the wood in one
  draw, the leaves in a vertex shader where a device has no mesh shaders or refuses the pipeline.
- The conditions of S2 and V3 are not measured first: both are implemented behind their bits
  and judged by what they return. S2 keeps the rule that the shadow of vegetation follows its
  sway: what the wind moves is drawn every frame, only geometry that cannot move is kept.
- The agent starts no game. The architect builds, measures with
  `tools\qa\vulkan\Measure-PlayerView.ps1` and compares frames with `tools\qa\Compare-Frames.py`.

| Card | Proposals | Owns | Must return (ms, reference scene) |
|---|---|---|---|
| P1 clouds and fire | C1, F1, then F2 | `Deferred/da_async.cpp`, the clouds phase and `da_clouds_march.h`, the fluid files of `Backend/`, new `fluid_*.cs` | 0.8 (C1 + F1), 1.2 with F2 |
| P2 the sun | S1, S3 (not kept); S2 if the architect's sub-slots show a static share of cascades 1-2 above 0.4 (not kept) | the sun phase, the direct accumulation, `shadow.h`, `accum_sun*.ps`, new `accum_sun_all.ps`, the minimum/maximum pass | 0.55, 0.85 with S2 |
| P3 vegetation | V1, V2; V3 if the architect's overdraw figure is 1.5 or more | `da_hzb.cpp`, new `da_hzb_spd.cs`, `da_veg.cpp`, `da_tree_cut.cs`, `da_grass_blades.cpp`, the wood, leaf, mass, bloom and grass shaders | 0.4, 1.0 with V3 |
| P4 the geometry buffer's reads | G1 (not kept: it changed the textures' filtering) | `sload.h` and the level's G-buffer shaders | 0.3 |

V4 and V5 are taken only if the sum of what the four cards return leaves the goal unmet.

### B1. Passes said outright; B2. Pipeline states (Engineer; serial; after T4)

`ARCHITECTURE.md` section 5.3. B1: `Context::BeginPass` / `EndPass` with attachments, load,
store, clear values and the rate image; the renderer's target helpers (`u_setrt` and the clear
calls around them) call it; the core's pending-clear and output-hazard guessing is removed where
no caller is left. B2: `gvk::PipelineState` made once per shader pass; the per-draw hash of four
state objects goes. Each: a recording-thread and game-thread time measurement before and after
(`r__stats` of the core), gates 5 and 6.

B1 is done. `gvk::Context` has `BeginPass(PassDesc)` / `EndPass()` and `ClearView`; the calls that
set targets, read them back, marked them dirty and cleared a view on its own are gone from the
core, and so are the pending clears and the separate shading-rate call (the rate image is the
pass's). The renderer's back end (`R_Backend_Runtime_device.h`) keeps one pass description:
`set_RT` / `set_ZB` edit it, a clear of one of its views becomes that attachment's load
operation, any other clear is a `ClearView`. A clear said before its draws' targets are whole -
the renderer names a pass in several calls - waits by view for the pass that names it next and
begins that pass as its load; anything else that records carries it out first. On the reference
frame the command stream is the one before it (1410 draws, 99 renderings, 413 barriers in 220
batches, 3 submissions; before: 1408, 99, 414 in 218), 13 clears a frame stay outside a load
operation (targets cleared and not drawn into at once: the fluid's volumes, the visor's drops,
the water's ripples), the speed is the same (43.9 FPS) and gate 5's frame differs from the
references by what two frames of one build differ by.

B2 is not taken: its premise did not survive the code. A draw does not hash four state objects.
The pipeline's description is made again only after a call that marks it dirty (a shader, a
target format, a state object where the device lacks the dynamic state for it), it is compared
with the bound one before anything is hashed, and with the extended dynamic state the blend,
rasteriser and depth states are no part of the key at all: 428 pipelines are bound a frame for
1,410 draws and none is created after the first frames. The reference frame is limited by the
graphics card (22.7 of its 22.8 ms), so a state object made per shader pass would return
nothing that can be measured, at the price of every blender's code.

### C1. The critic (Fable; once, after T5)

One pass over the whole diff since the commit before T0, with every risk listed up front:
lifetime of objects without COM (double release, leak, release on the wrong thread), the
command stream holding raw pointers, names that changed value, formats and typeless views,
reflection differences that shift a constant, DDS edge cases (volume mips, cube arrays, legacy
luminance formats), math conventions (row or column order, handedness, w), the loading
presenter's thread against the submit thread, the rate image on targets of another size, the
frozen renderers' builds, every gate's honesty (does it test what it says). Findings come back
ranked; the architect fixes them and proves each with a targeted check. No second pass.

## 4. Ledger

| Task | State | Commit | Proof |
|---|---|---|---|
| Light flips on Vulkan | done | 87d3037f0 | frame flips tool, stand |
| Fire on Vulkan (rate image reached the simulation) | done | 89c8f4dc6 | volume dumps: projection reads `p[x+1]-p[x-1]`; picture against DirectX 11 |
| Inventory | done | (with the plan) | `INVENTORY.md` |
| P0 frame anatomy | done | b365a5be5 | named 99.8 % of the frame on both interfaces; `ARCHITECTURE.md` section 11 |
| M0 math header | done | b365a5be5 | `simd_check`: 38 functions bit-exact |
| I1 image library | done | (with the fork) | `image_check`: 18,495 compared, 0 different |
| S1 shader front | done | (with the fork) | `pack_convert --check-only`: 782 shaders, 0 unexplained; `--prove-all`: 2,466 resources, 0 differ |
| Speed design | done | (with the fork) | `PERF_DESIGN.md` |
| F1 the fork | done | (with the fork) | gate 5 PASS against three references of the build before it; the frozen renderers' units unchanged |
| A1 stage 1: the rename | done | 2f09a4297 | gate 5 PASS; names gate: interface 976 -> 72, d3d 2239 -> 536 |
| S2 shaders into the tree | done | c6af68920 | offline: 484 shaders, constant tables, resources and bindings identical; gate 3 clean |
| I2 images, M1 math and NVAPI | done | 7ab7d866e | gate 5 PASS; the load log has no texture or shader failure |
| A1 stages 2-4: own types, no DXGI, file names | done | 014365ab5, 5fcbc7aeb, 4d4c6ee90 | gates 1-3 clean (allow-list: the DXC front, format numbers in comments); gate 5 PASS; gate 6: 35.6 FPS before it |
| E1 the engine without a graphics device of its own | done | 17ede0ab5, 89860faf8, b531ae942, da09c6c74 | the loading screens' QA on Vulkan; the renderer modules loaded on demand |
| P1-P4 the speed wave, closed | done | (with the wave) | gate 6 in the player's mode: Vulkan 43.7 FPS against DirectX 11's 35.9 (1.22); gate 5 PASS per proposal |
| B1 passes said outright | done | (with the passes) | the reference frame's command stream unchanged, 43.9 FPS, gate 5 inside the run-to-run spread |
| B2 pipeline states | not taken |  | section 3, B2: the lookup is not per draw |
| C1 the final review | done | (with its fixes) | one pass over the whole change: a clear kept past a command list's end, the mesh draw's bound of groups, the casters of kept cascades, the depth ranges built unread, the documents' kept and not-kept lists; all fixed |
| T6 the gates of the final build | done | (with the review's fixes) | gates 1-4 clean; gate 5 PASS, the frame inside the spread of three references; gate 6 in the player's mode: 43.1-43.5 FPS over four runs against DirectX 11's 35.9 (1.20-1.21); gate 7: ray tracing at the highest quality with its three effects 22.9 FPS, DLSS 55.0, FSR 56.2, XeSS 61.4, FSR frame generation over FSR; gate 8: the two accepted reports of ARCHITECTURE.md 5.4 and no other error |

The order changed on 2026-12-09: S2, I2 and M1 ran before A1's stages 2-4, on the alias names of
stage 1, so that the project's own types replace the aliases in a tree that no longer needs
DirectXTex, the Direct3D reflection or DirectXMath, and no temporary bridge between the two type
sets is written. Baseline of gate 6 (2026-12-09, ray traced occlusion off on both): DirectX 11
36.0 FPS, Vulkan 34.7 FPS (-3.6 %); the goal is 43.2.
