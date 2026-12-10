# Vulkan-native renderer: architecture

The target state of the Vulkan renderer of Dead Air Refined and the rules every task of
`PLAN.md` works under. The present state is described by `docs/dead-air/VULKAN_RENDERER.md`
(the layer) and `INVENTORY.md` (its DirectX surface, counted).

## 1. Goals

| Id | Goal | Proof |
|---|---|---|
| G1 | The Vulkan renderer is built from a source tree of its own that names no DirectX type, includes no DirectX header, links no DirectX library and loads no DirectX module | Gates 1-4 of section 10 |
| G2 | On the reference scene Vulkan is at least 20 % ahead of DirectX 11 with no upscaler and no frame generation | Gate 6 |
| G3 | Ray tracing, DLSS, FSR, XeSS and frame generation work on Vulkan | Gate 7 |
| G4 | DirectX 11 (`xrRender_R4`) and DirectX 12 (`xrRender_R5`) stay buildable and loadable, frozen: they receive fixes of defects only | Gate 5 |
| G5 | The picture of the Vulkan renderer does not change except where a task says so | Gate 5 |

Not goals: another operating system (nothing may make one harder: Win32 is named in the
swap chain, the loader and the window code only), a change of the shading language, a change of
what the renderer draws.

The reference scene: the save `qa_qs4` on the stand (`tools/qa/dx12/Invoke-Dx12Stand.ps1`,
scenario `user_view`), the player's own `user.ltx`, 2560x1440, FXAA, no upscaler, no frame
generation, ray tracing off on both renderers (`r__rtao 0`, `r__rt_gi 0`, `r__rt_shadows 0`, `r__rt_reflections 0`). Reference hardware: GeForce RTX 3070 Laptop
(8 GB, 100 W limit). Measured on 2026-12-08: DirectX 11 36.1 FPS, Vulkan 33.4-34.4 FPS, both
bound by the graphics card (95-100 % busy). G2 is Vulkan at 43.3 FPS or more.

## 2. The present state in one paragraph

`xrRender_R6.dll` is the DirectX 11 renderer's sources (`xrRender`, `xrRender_R2`,
`xrRenderPC_R4`, `xrRenderDX11`: 301 listed files, 126,351 lines, 196 more headers) compiled
with `USE_DX11`, `XR_VULKAN`, `XR_NATIVE` against `xrVulkan` (`src/Layers/xrRenderVK`,
21 thousand lines), a static library that implements the Direct3D 11 and DXGI COM interfaces
on a Vulkan 1.3 device. The render code speaks Direct3D 11 at 837 call sites over 121 methods,
44 interface types, 304 structure and enumeration names and 55 formats; it compiles its
shaders through the DXC service of `xrD3D12`, reflects their DXIL twins through the Direct3D 12
reflection interfaces, loads textures through DirectXTex and computes with DirectXMath. The
engine's splash and its loading presenter create Direct3D 11 devices of their own.

## 3. The decision

1. **A tree of its own.** The Vulkan renderer's sources are forked from the shared render
   sources into `src/Layers/Vulkan` by a script, with every preprocessor branch of another
   interface resolved. The shared tree stays for the two frozen renderers and loses its Vulkan
   branches. From the fork on, a change of the renderer is a change of the Vulkan tree.
2. **An interface of its own.** The layer becomes the renderer's core: its public interface
   (`gvk`) is declared in headers of the project that include no Windows SDK graphics header.
   The first step renames and narrows (section 5.2), the second reshapes the parts whose
   Direct3D 11 form costs something (section 5.3).
3. **SPIR-V only.** A shader is HLSL compiled straight to SPIR-V; what the renderer needs to
   know of it is read from the SPIR-V. No DXIL, no DXBC, no Direct3D reflection.
4. **Libraries of its own for images and math**, or libraries that carry no DirectX name.
5. **The engine starts no Direct3D device on the Vulkan path.**
6. **Speed is bought on the graphics card**: the scene is bound by it, so the work is fewer
   and cheaper passes, measured pass by pass, never a guess.

## 4. Source tree

```
src/Layers/Vulkan/
  Core/       the device: loader, memory, objects, command stream, recording, pipelines,
              descriptors, swap chain, ray tracing, vendor interop (was xrRenderVK)
              public: gvk.h, gvk_types.h, gvk_format.h, gvk_native.h
  Shader/     HLSL -> SPIR-V front, SPIR-V reflection, shader container, pack reader
  Image/      DDS reader, mip chains, block compression, picture writers
  Render/     scene code shared by every pipeline: models, visuals, shader manager, particles,
              details, wallmarks (was xrRender)
  Deferred/   the deferred pipeline, its phases and the da_* features (was xrRenderPC_R4)
  Deferred/Base/  the part that came from xrRender_R2
  Backend/    the renderer's device front: HW, state cache, buffers, textures, fluid, timers
              (was xrRenderDX11)
  Module/     precompiled header, entry point (was xrRenderPC_R6)
  CMakeLists.txt
tools/vulkan_native/   the fork script, the rename table and script, the pack converter, the gates
```

Targets: `xrVulkanCore` (static, was `xrVulkan`), `xrVulkanShader`, `xrVulkanImage` (static),
`xrRenderPC_R6` (the module; its output keeps the name `xrRender_R6.dll`, which `user.ltx`
(`renderer renderer_r6`), the engine's loader, the installer and the update manifests name).

The shared tree (`xrRender`, `xrRender_R2`, `xrRenderPC_R4`, `xrRenderDX11`) is compiled by
`xrRender_R4` and `xrRender_R5` only. `xrRenderPC_R6` and `xrRenderVK` are gone from it.

The classes that implement the engine's render interfaces keep the names the engine knows them by
(`dxRenderFactory`, `dxRainRender`, `dxFontRender`, `dxRender_Visual` and the like, with their files): the
engine's headers befriend them by name in each renderer's namespace, and the prefix names a role, not an
interface of DirectX. Goal G1 is about types, headers, libraries and modules; gate 1 does not count these names.

## 5. The core (`gvk`)

### 5.1 What stays as it is

The parts of the layer that are already native and proven:

- Vulkan 1.3 baseline: dynamic rendering, synchronization2, timeline semaphores; optional
  abilities behind capability flags (ray query and acceleration structures, fragment shading
  rate, descriptor indexing, host query reset, swap chain maintenance, present wait).
- Three threads: the game thread writes a command stream, a recording thread replays it into
  command buffers, a submit thread submits and presents. Deferred contexts record at call time
  on the worker that fills them.
- One timeline for every submission; objects die through the deferred releaser after the
  submission that used them last.
- A state-keyed pipeline cache with a persisted `VkPipelineCache`, a recorded pipeline list
  replayed at load on worker threads, fast-linked pipelines replaced by optimised ones.
- Dynamic and renamed buffers out of per-context heaps, uploads through a staging ring.

### 5.2 Step A: the interface under its own names

Zero change of behaviour; the proof is frame parity.

- **Headers.** `gvk_types.h`: every enumeration, flag set, structure and constant the renderer
  names, under `gvk` names, with the numeric values the code relies on. `gvk_format.h`:
  `gvk::Format`, an enumeration of the project (typeless and view formats included); the core
  maps it to `VkFormat` by table. `gvk.h`: the object interfaces with exactly the methods the
  renderer calls (121 today). `gvk_native.h`: what `vk_api.h` offered as escape hatches (ray
  tracing, shading rate, vendor interop, statistics), as part of the interface.
- **Objects.** `gvk::Object` is the root: `AddRef` / `Release`, intrusive count. No `IUnknown`,
  no `QueryInterface`, no interface identifiers, no private data by GUID. A cast that
  `QueryInterface` did becomes a typed accessor of the object (`Resource::AsTexture2D()`).
- **Names.** One table (`tools/vulkan_native/names.json`), made by rule and reviewed by hand:
  - `ID3D11Texture2D` -> `gvk::Texture2D` (interfaces: the prefix dropped),
    `ID3D11DeviceContext` -> `gvk::Context`, `IDXGISwapChain` -> `gvk::SwapChain`,
    `ID3DBlob` -> `gvk::Blob`;
  - `D3D11_TEXTURE2D_DESC` -> `gvk::Texture2DDesc` (structures and enumeration types: Pascal
    case);
  - `D3D11_BIND_SHADER_RESOURCE` -> `gvk::BIND_SHADER_RESOURCE` (enumerators and constants: the
    prefix dropped, unscoped, so flag arithmetic stays as written);
  - `DXGI_FORMAT_R8G8B8A8_UNORM` -> `gvk::FORMAT_R8G8B8A8_UNORM`;
  - the 210 aliases of `xrRenderDX11/CommonTypes.h` resolve to the same `gvk` names and the
    alias header goes;
  - the Direct3D 9 vertex vocabulary (`D3DVERTEXELEMENT9`, `D3DDECLTYPE_*`, `D3DDECLUSAGE_*`,
    `D3DFORMAT`, `D3DCOLOR`, FVF bits) -> `gvk::VertexElement`, `gvk::DECLTYPE_*`,
    `gvk::DECLUSAGE_*`, `gvk::LegacyFormat`, `u32`, `gvk::FVF_*` in `gvk_vertex.h`.
- **Results.** The return type stays `HRESULT` (a Windows type, not a DirectX one); the DXGI
  error codes the code tests become `gvk::ERR_DEVICE_REMOVED` and the like with the same values.
- **Adapters and modes.** Adapter and output enumeration reads Vulkan physical devices and the
  Win32 display API; no DXGI factory.
- **Namespace.** Public names live in `gvk`; the implementation in `gvk::impl`. `xrvk` and
  `xrnative` are gone.

### 5.3 Step B: the parts that become Vulkan-shaped

Each is a task of its own with a measurement before and after; none is taken on faith.

| Part | Direct3D 11 form today | Form after | Why |
|---|---|---|---|
| Passes | `OMSetRenderTargets` + `Clear*`, the core guesses load and store operations and queues clears | `Context::BeginPass(desc)` / `EndPass()` with the attachments, load, store and clear values said by the caller | the guess is the source of the pending-clear and hazard code; a pass said outright is a rendering begun once |
| Pipelines | four state objects, shaders and a layout hashed at every draw | a pipeline state made once per shader pass (`gvk::PipelineState`), the cache keyed by it, the pass's formats and the topology | the per-draw hash and the state diff go |
| Textures of a pass | slot by slot, diffed per draw | a binding table made once per shader pass, dynamic slots apart | fewer descriptor writes |
| Rate image | a renderer-wide state that must be reset by hand | an attachment of the pass, like colour and depth | the fire defect of 2026-12-08 cannot recur |

The register model (a binding is a class base plus the HLSL register) stays: the shaders and
the constant tables are built on it, and a global bindless set would move work on the
processor of a renderer that is bound by the graphics card. It is reconsidered only if a
measurement of the recording thread asks for it.

### 5.4 Rules of the core

- One place calls each Vulkan entry family: creation in `*_objects`, recording in `*_context_*`,
  submission in the submit thread. A feature that needs a new command adds it to the stream.
- Every optional ability has a flag in `Caps`, a refusal path and a line in the start log.
- Nothing waits on the graphics card on the game thread except an explicit read-back.
- A validation layer run of the reference scene has no error (`-vkdebug`, the SDK's layer on the
  loader's path through `VK_ADD_LAYER_PATH`). Known and accepted, four reports:
  - `vkResetQueryPool` per pool while a command buffer in flight names another slot of that
    pool: the core tracks slots, each returned through the timeline (checked 2026-12-08);
  - Reflex's calls on the game and recording threads (`vkSetLatencyMarkerNV`,
    `vkLatencySleepNV`) against the swap chain's use on another thread - the recording and
    submit threads, AMD FSR frame generation's presenter thread (`vkAcquireNextImageKHR`,
    `vkQueuePresentKHR`) - when a marker or the sleep falls inside an acquire or a present
    (checked 2026-12-10). The
    markers are timestamps Streamline's Reflex takes on the thread that reaches the frame's
    stage, and `VK_NV_low_latency2` describes them as given by the simulation and the render
    threads; held until the present returns, a marker would stall the simulation behind a
    present that waits for the frame queue. The chain a marker names is alive: a swap chain is
    made again only on the thread that sets those markers, with the submit thread drained;
  - AMD FSR's runtime writes three components into a four-component storage image
    (`rw_output`, a compute shader of the prebuilt `amd_fidelityfx_framegeneration_vk.dll`;
    checked 2026-12-10 with FSR SDK 2.4.0, frame generation 4.0.2). The SPIR-V is AMD's and
    the alpha of that image is not shown; it goes away with a runtime that writes four;
  - at the game's exit, objects still alive when the device goes (checked 2026-12-10, the same
    17 after one reset or five): three semaphores of AMD FSR frame generation's swap chain,
    which the runtime keeps although its context and its chain were destroyed through its own
    calls; the overlay of RivaTuner Statistics Server's Vulkan layer (a render pass, two
    pipelines and their descriptors), when it runs; and four shader modules of the engine's
    screen and sun shaders, held by objects the engine has not freed when its device goes. Nothing of it
    grows while the game runs.
  With its frame generation on, that runtime receives the presented image in
  `SHADER_READ_ONLY_OPTIMAL` (`SwapChainProvider::ReadsPresentedImage`: its own passes compose
  it) and makes its composition pipelines with a static line width of 0, which the device's
  `wideLines` allows.

## 6. Shaders

- **Language and compiler.** HLSL through DXC with `-spirv`. DXC is a compiler library loaded
  on demand (`dxcompiler.dll`), named in one translation unit of `Shader/`; a shader found in
  the pack never loads it. `dxil.dll` is not needed by the Vulkan renderer.
- **Bindings said at compile time.** The compile shifts the register classes far apart and keeps
  every resource (`-fspv-preserve-bindings`); then `spirv::AssignRegisters` gives each resource
  the class base plus the register the Direct3D compiler gives it - a named register stays
  reserved, every other resource that is read takes the lowest free one of its class in
  declaration order - and removes what is not read (`SHADERS.md` section 2). DXC's own
  numbering of resources without a register follows no class order, which is why its automatic
  shift is not used. The renumbering pass of the layer goes.
- **Reflection from SPIR-V** (`Shader/gvk_spirv_reflect.*`, the project's own reader): resources
  (name, class, register, dimension, array size), constant buffers (members: name, offset,
  size, rows, columns, elements, type), the stage's inputs and outputs by semantic, the compute
  group size, the abilities a module asks for. The constant tables of the render code are built
  from it; `ID3D12ShaderReflection` and the alias layer over it go.
- **Container v2**: header, stage, entry, reflection block, SPIR-V. Cache directory of its own.
- **The pack.** The shipped pack of the Vulkan renderer is converted offline from the present
  one (`tools/vulkan_native/pack_convert`): no shader is compiled again. The converter is the
  one place that still reads a DXIL twin, and it is a tool, not the renderer.
- **Gate.** For every shader of the pack the project's reflection of the stored SPIR-V equals
  the reflection the present container was built from: names, registers, offsets, sizes.

## 7. Images

`Image/` replaces DirectXTex and WIC in the Vulkan renderer:

- a DDS reader (legacy and DX10 headers; 2D, cube, volume, arrays; every format the game ships)
  that describes a file in place, so a texture is uploaded from the mapped file;
- mip chain generation with the filter the present code asks DirectXTex for;
- block compression where the renderer bakes (the vegetation bakes, the cloud map, the built
  textures), by a permissively licensed encoder vendored under `Externals/`;
- writers for the screenshot formats (JPG, PNG, TGA, DDS).

Proof: every DDS of the game parses to the description DirectXTex gives (a tool compares them
over the whole texture tree); a baked or captured picture matches the present one within the
encoder's error.

## 8. Math and small dependencies

DirectXMath (287 sites in 11 files) becomes the engine's own vectors and matrices plus
`Core/gvk_simd.h` where the code needs four-wide arithmetic. NVAPI (12 sites) becomes Vulkan
device and driver properties. AGS, DirectStorage headers, `d3dcompiler`, `dxguid`, `dxgi`,
`xrD3D12`, DirectXTex and DirectXMath leave the link line of the module. Streamline, FidelityFX
and XeSS stay: each is used through its Vulkan interface.

## 9. The engine

- **Splash** (`xrEngine/grizzly_splash.cpp`): drawn without a graphics device.
- **Loading presenter** (`xrEngine/da_loading_presenter.cpp`): the engine keeps its interface;
  the picture is made by a backend the active renderer provides. The Direct3D 11 backend is
  the present code, used by the frozen renderers. The Vulkan backend lives in the core: its
  own thread composes the layers (picture, animated picture, video frames decoded to system
  memory, shader, HTML drawn once) into a window and a swap chain of its own, with the
  renderer's device: a graphics-family queue kept for it (`DeviceCreateInfo::loadingQueue`,
  `GetLoadingDevice`), or the graphics queue under its lock where the family has none to spare.
  One device in the process: with a second one, an overlay that hooks the presents (RivaTuner
  Statistics Server) crashed the driver presenting the loading screen. An SDK's own idle waits
  are the layer's (`SdkWaitFunction`, handed to AMD FSR through its device functions and its
  imports): an empty batch with a fence on each queue of the renderer's under the queue's lock,
  the SDK's own queues waited for as they are, the fences waited for with no lock held - such a
  wait may last until the game goes on (FSR's presenter waits for the game's next frame), and a
  lock held across it stopped the game for good when frame generation was switched off. The
  loading screen's queue holds nothing of an SDK's and is left out. A swap chain is made and
  destroyed under `Device::quietLock`, where Streamline's proxies may wait for the whole device,
  and the presenter holds it around every use of its queue; both take it answering their
  windows, since a present and a swap chain's change may each wait for the other thread's
  window. The game never waits for the presenter without a limit: a swap chain's change waits
  250 ms for the lock and then goes on without it, marked so that the presenter does not come
  back in the middle of it; a hide waits 100 ms, the shutdown 8 s (longer than any of the
  presenter's own bounded waits), after which the thread is left behind and touches nothing of
  the device again. The presenter's own idle wait is an empty submit and a fence waited for
  with no lock held. A presenter that has not gone round its loop for 2 s counts as not shown:
  the game draws its loading screen itself. The hang watchdog logs the presenter's stack beside
  the main thread's. The presenter's queue never waits for its window: an image is acquired
  with a fence its thread waits for (500 ms at most; one never released is put aside and the
  chain made again), never with a semaphore its frame waits for. A window hidden at a loading's
  end before the presentation engine let such an image go kept that semaphore unsignalled for
  good: the presenter's queue stopped, and with it every wait for the device - the presenter's
  own idle wait under the quiet lock, then an overlay's present hook (RivaTuner Statistics
  Server) waiting for its fence on that queue -, and the game with them at the next device
  reset. A module's screens look on Vulkan as they do on DirectX 11.
- **Renderer modules are loaded on demand.** Today the process holds all three renderer modules
  whatever the choice (measured 2026-12-08: on Vulkan `xrRender_R4.dll` and `xrRender_R5.dll`
  are loaded and bring `d3dcompiler_47.dll` with them). The module of the mode that was asked
  for is loaded and tested first; another one is loaded only when that test fails and the
  fallback looks for a suitable mode. The options offer the modes of a module that was not
  loaded by name; its hardware test runs in the start that chooses it.
- **The crash report's memory figures** (`xrCore/Debug/CrashReport.cpp`) come from the active
  renderer through a provider it registers (Vulkan: the memory budget extension's figures, kept
  current by the core); without a provider the present DXGI query runs, which is what the
  frozen renderers use.
- With the renderer set to Vulkan the process creates no Direct3D device and loads neither
  `d3d11.dll` nor `dxgi.dll` on its own account (a vendor library, the graphics driver and
  Windows load what they like; `tools/vulkan_native/modules_gate.py` tells them apart).

## 10. Gates

Run by `tools/vulkan_native/gates.py`; a wave is done when its gates pass.

1. **Names.** No DirectX identifier in `src/Layers/Vulkan`: `ID3D*`, `IDXGI*`, `D3D11_*`,
   `D3D10_*`, `D3D12_*`, `D3D_*`, `DXGI_*`, `D3DX*`, `D3DFMT_*`, `D3DDECL*`, `DirectX::`, `XM*`
   functions and types, `NvAPI_*`, `IWIC*`, `ComPtr`, `__uuidof`, `IID_*`, `USE_DX11`,
   `XR_VULKAN`, `XR_NATIVE`. The allow-list of a wave names what a later wave removes; it is
   empty at the end, but for the one translation unit that names `dxcapi.h`.
2. **Headers.** No translation unit of `xrVulkanCore`, `xrVulkanShader`, `xrVulkanImage` or
   `xrRenderPC_R6` depends on a DirectX header (the dependency list ninja keeps): `d3d*.h`,
   `dxgi*.h`, `D3DX*`, `DirectX*`, `wincodec.h`, `nvapi*.h`, `amd_ags.h`, `dstorage*.h`.
3. **Imports.** `xrRender_R6.dll` imports none of `d3d11.dll`, `dxgi.dll`, `d3d12.dll`,
   `d3dcompiler_47.dll`, `dxcompiler.dll`, `dxil.dll`, `nvapi64.dll`, `amd_ags_x64.dll`.
4. **Modules at run time** (`tools/qa/vulkan/Check-Modules.ps1`, which runs
   `tools/vulkan_native/modules_gate.py` on the stand's process once the reference save draws).
   For every DirectX module the process holds it names the loaded modules that import it and
   the engine's own modules whose bytes hold its file name; the gate fails when a module of the
   engine does either. The frozen renderers' modules are not in the process.
5. **Parity.** `tools/qa/Compare-Frames.py` over lossless frames of the pinned scene: the new
   build against the references of the build before the wave, inside the spread the references
   have among themselves. `xrRender_R4` and `xrRender_R5` load the reference save.
6. **Speed.** The reference scene in the player's mode (`tools/qa/vulkan/Measure-PlayerView.ps1`, ray tracing and the
   GPU log off): one Vulkan run against the DirectX 11 figure fixed on 10.12.2026 (35.9 FPS). DirectX is frozen and
   is not measured again.
7. **Features.** One run each on Vulkan: ray tracing at the highest quality, DLSS, FSR, XeSS,
   frame generation; each prints its state line and draws a frame.
8. **Validation.** One run of the reference scene with `-vkdebug`: no error but the accepted
   ones of section 5.4.

## 11. Speed

The frame of the reference scene on 2026-12-08, milliseconds on the graphics card, the engine's own timers
(`r__gpu_log`; 99.8 % of the frame is named since task P0). Vulkan ran its ray traced ambient occlusion in
this sample (`r__rtao 1`), DirectX 11 has none: the fair pair switches it off, which takes about 1.5 ms off
the Vulkan column (occlusion and the acceleration structure).

| Part | Vulkan | DirectX 11 |
|---|---|---|
| frame | 28.9 | 26.3 |
| vegetation: trees | 4.95 | 4.40 |
| vegetation: shrubs, grass, grass generation, bending | 4.45 | 3.60 |
| sun: shadow maps of the three cascades | 3.13 | 3.51 |
| sun: accumulation of the three cascades | 2.71 | 3.02 |
| geometry buffer (static 1.39 / 0.94, dynamic 0.27 / 0.21) | 1.72 | 1.19 |
| lights (shadow maps 0.43, volumes 0.87) | 1.47 | 1.46 |
| volumetric cloud march | 1.59 | 2.09 |
| ambient occlusion (ray traced on Vulkan, screen space on DirectX 11) | 2.48 | 1.37 |
| acceleration structure | 0.35 | 0 |
| forward (the barrel fire: simulation 1.56 / 1.26, drawing 0.92 / 0.89) | 2.59 | 2.25 |
| first combine pass | 0.69 | 0.66 |
| post (sun shafts 0.52 / 0.96), bloom, anti-aliasing, reflections | 1.94 | 2.16 |
| the rest (ripples, rate image, cloud map, after the frame) | 0.9 | 0.6 |

The scene is vegetation: a third of the frame. The target is a frame 20 % shorter than DirectX 11's in the
same pair of runs: about 21.9 ms against 27.4 ms today with the ray traced occlusion off. The order of work:

1. **Vegetation** (9.4 ms): what the trees' 5 ms are made of (geometry buffer, shadow passes, overdraw of
   alpha-tested leaves), then the cheapest way to draw the same leaves: a depth pass that settles alpha
   once, occlusion against the depth pyramid, generation of grass only when its input changed.
2. **Sun** (5.8 ms): the far cascades refreshed in turn with the swaying vegetation still moving in them;
   the three accumulation passes as one.
3. **What Vulkan loses to DirectX 11 for no reason of the picture**: the static geometry buffer (+0.45 ms),
   trees (+0.55 ms), shrubs and grass (+0.85 ms), the fire's simulation (+0.3 ms): shader code compared
   instruction for instruction, sampler state, the SPIR-V optimiser's performance passes.
4. **The fire's simulation** (1.6 ms for one barrel): the pressure solve at the rate its picture needs.
5. **Overlap**: compute work (grass generation, the simulation, occlusion) on the compute queue while the
   shadow maps are rasterised, where the measurement shows a gain on the reference card.

Rules: a change keeps the picture or is offered as a preset choice; nothing is hidden or thinned for a
fraction of a millisecond; a number is taken in a pair of runs of the two renderers in turn, the card at its
limit, and compared with the same pair of the build before.

## 12. Vendor features on Vulkan

| Feature | Way | State |
|---|---|---|
| Ray tracing | ray queries in the lighting shaders, acceleration structures in the core | present, kept |
| DLSS, Reflex | Streamline's Vulkan interface | present, kept |
| FSR upscaling and frame generation | FidelityFX SDK, Vulkan backend | present, kept |
| XeSS | XeSS SDK, Vulkan | present, kept |
| DLSS frame generation | Streamline; needs a card the reference machine is not (RTX 40 and newer) | offered where Streamline reports it; not provable on the reference card |
| Variable rate shading | `VK_KHR_fragment_shading_rate`, the rate image an attachment of the pass | present; step B makes it a pass attachment |

## 13. What the frozen renderers keep

`xrRender_R4` and `xrRender_R5` build from the shared tree with their present libraries. A
defect that stops the game is fixed there; a feature is not added. The engine's Direct3D 11
splash and presenter code stays only as their backend. Removing the two renderers is a
separate decision of the author.
