# Vulkan-native renderer: architecture

The architecture of the Vulkan renderer of Dead Air Refined, the game's one renderer: the goals it
was given a source tree of its own for in 1.7.0, the tree, its core, its shaders, images and math,
and the gates that hold it. The renderer itself is described by `docs/dead-air/VULKAN_RENDERER.md`;
how the program went and what it refused is `docs/dead-air/history/VULKAN_PROGRAM.md`.

## 1. Goals

| Id | Goal | Proof |
|---|---|---|
| G1 | The Vulkan renderer is built from a source tree of its own that names no DirectX type, includes no DirectX header, links no DirectX library and loads no DirectX module | Gates 1-4 of section 10 |
| G2 | On the reference scene, with no upscaler and no frame generation, Vulkan runs at least 20 % faster than DirectX 11 did (43.3 FPS or more) | Gate 6 |
| G3 | Ray tracing, DLSS, FSR, XeSS and frame generation work on Vulkan | Gate 7 |
| G4 | Withdrawn: DirectX 11 (`xrRender_R4`) and DirectX 12 (`xrRender_R5`) stayed buildable and frozen until 1.7.0 removed them | - |
| G5 | The picture of the Vulkan renderer does not change except where a task says so | Gate 5 |

Not goals: another operating system (nothing may make one harder: Win32 is named in the
swap chain, the loader and the window code only), a change of the shading language, a change of
what the renderer draws.

The reference scene: the save `qa_qs4` on the stand (`tools/qa/stand/Invoke-Stand.ps1`,
scenario `user_view`), the player's own `user.ltx`, 2560x1440, FXAA, no upscaler, no frame
generation, ray tracing off (`r__rtao 0`, `r__rt_gi 0`, `r__rt_shadows 0`, `r__rt_reflections 0`). Reference hardware:
GeForce RTX 3070 Laptop (8 GB, 100 W limit). Measured on 2026-12-08, before the work: DirectX 11 36.1 FPS, Vulkan
33.4-34.4 FPS, both bound by the graphics card (95-100 % busy); hence G2's 43.3 FPS. Reached on 2026-12-10:
43.1-43.5 FPS.

## 2. Where it came from

Until the fork of 1.7.0 `xrRender_R6.dll` was the DirectX 11 renderer's sources (`xrRender`, `xrRender_R2`,
`xrRenderPC_R4`, `xrRenderDX11`: 301 listed files, 126,351 lines, 196 more headers) compiled with `USE_DX11`,
`XR_VULKAN`, `XR_NATIVE` against `xrVulkan` (`xrRenderVK`, 21 thousand lines), a static library that
implemented the Direct3D 11 and DXGI COM interfaces on a Vulkan 1.3 device. It
compiled its shaders through the DXC service of the DirectX 12 layer, reflected their DXIL twins through the Direct3D 12
reflection interfaces, loaded textures through DirectXTex and computed with DirectXMath; the engine's splash and its
loading presenter created Direct3D 11 devices of their own. The fork gave it the tree of section 4; the shared tree
and the DirectX renderers built from it were removed later in 1.7.0.

## 3. The decision

1. **A tree of its own.** The Vulkan renderer's sources were forked from the shared render
   sources into `src/Layers/Vulkan` by a script, with every preprocessor branch of another
   interface resolved. A change of the renderer is a change of this tree; the shared tree and
   the fork's tools are gone.
2. **An interface of its own.** The layer is the renderer's core: its public interface
   (`gvk`) is declared in headers of the project that include no Windows SDK graphics header.
   The first step renamed and narrowed (section 5.2), the second reshaped the parts whose
   Direct3D 11 form cost something (section 5.3).
3. **SPIR-V only.** A shader is HLSL compiled straight to SPIR-V; what the renderer needs to
   know of it is read from the SPIR-V. No DXIL, no DXBC, no Direct3D reflection.
4. **Libraries of its own for images and math**, or libraries that carry no DirectX name.
5. **The engine starts no Direct3D device.**
6. **Speed is bought on the graphics card**: the scene is bound by it, so the work is fewer
   and cheaper passes, measured pass by pass, never a guess.

## 4. Source tree

```
src/Layers/Vulkan/
  Core/       the device: loader, memory, objects, command stream, recording, pipelines,
              descriptors, swap chain, ray tracing, vendor interop (was xrRenderVK)
              public: gvk*.h, a subject each; vk_api.h, the device's making
  Shader/     HLSL -> SPIR-V front, SPIR-V reflection, shader container, pack reader
  Image/      DDS reader, mip chains, block compression, picture writers
  Backend/    the renderer's device front: HW, geometry and its buffers, sampler states, compiled
              shaders, timers (was a part of xrRenderDX11)
  Render/     scene code shared by every pipeline: the list of commands and its bindings, textures,
              models, visuals, shader manager, particles, details, wallmarks, fluid (was xrRender)
  Deferred/   the deferred pipeline, its phases, the console and the entry point (was xrRenderPC_R4)
  Deferred/Base/  the part that came from xrRender_R2
  CMakeLists.txt
tools/vulkan_native/   the gates
```

Targets: `xrVulkanCore` (static, was `xrVulkan`), `xrVulkanShader`, `xrVulkanImage` (static),
`xrRenderBackend`, `xrRenderScene` and `xrRender` (object libraries of the folders `Backend`, `Render` and `Deferred`,
linked into `xrEngine.exe`; the module `xrRender_R6.dll` until 1.7.0). The engine selects `renderer_r6` itself at the start; the `renderer` command is not
saved, and a `renderer` line of an older `user.ltx` changes nothing).

The shared tree (`xrRender`, `xrRender_R2`, `xrRenderPC_R4`, `xrRenderDX11`), `xrRenderVK`, `xrRenderPC_R6` and
the DirectX renderers built from the shared tree are removed (1.7.0).

The classes that implement the engine's render interfaces keep the names the engine knows them by
(`dxRenderFactory`, `dxEnvironmentRender`, `dxRender_Visual` and the like, with their files): the
engine's headers befriend them by name in each renderer's namespace, and the prefix names a role, not an
interface of DirectX. Goal G1 is about types, headers, libraries and modules; gate 1 does not count these names.

## 5. The core (`gvk`)

### 5.1 What stays as it is

The parts of the layer that are already native and proven:

- Vulkan 1.3 baseline: dynamic rendering, synchronization2, timeline semaphores; optional
  abilities behind capability flags (ray query and acceleration structures, fragment shading
  rate, descriptor indexing, host query reset, swap chain maintenance, present wait, AMD's
  anti-lag, NVIDIA's low latency mode).
- Three threads: the game thread writes a command stream, a recording thread replays it into
  command buffers, a submit thread submits and presents. Deferred contexts record at call time
  on the worker that fills them.
- One timeline for every submission; objects die through the deferred releaser after the
  submission that used them last.
- A state-keyed pipeline cache with a persisted `VkPipelineCache`, a recorded pipeline list
  replayed at load by jobs of the background, fast-linked pipelines replaced by optimised ones.
- Dynamic buffers out of per-context heaps, constants out of the frame's memory, uploads through a staging ring.
- Memory that images share by turns (`TransientHeap`): the renderer says which lie over one another, the layer follows who
  holds the bytes and orders the turns.
- Every setup of a constant (`R_constant_setup`) states its rate: the frame's, the view's or the draw's. A buffer of a
  context takes the frame's and the view's values once in their epoch (`ConstantEpoch`), whatever number of tables name
  it; a value set by hand over such a constant is given back by the setup at the next table. What the frame's constants
  are made from is settled before the frame begins, and `ConstantEpoch::frame_changed()` follows a change within it.
- The constants of the shaders lie by that rate (SHADERS.md, 1.1): one block of the frame and one of the view for all of
  the game's shaders, the blocks of a draw, and a shader's own uniforms for what its pass sets.
- A pass is its plan, made when its shader is made (`SPass`): the state objects, the program (`SProgram` over
  `gvk::Program`: the shaders of the draw with the layout of their sets and the hash their pipelines are looked up by),
  the blocks and slots of its constants, the slots of its textures. What a shader declares is met by name there and
  nowhere else, so the shaders of a mod bind as the game's do. `CBackend::set_Pass` compares and binds what is ready; a
  compute pass (`SPass::compute`) goes the same way and leaves the program and the states of the draws alone.

### 5.2 Step A: the interface under its own names (done)

Zero change of behaviour; the proof was frame parity.

- **Headers.** `gvk_types.h`: every enumeration, flag set, structure and constant the renderer
  names, under `gvk` names, with the numeric values the code relies on. `gvk_format.h`:
  `gvk::Format`, an enumeration of the project (typeless and view formats included); the core
  maps it to `VkFormat` by table. `gvk.h`: the object interfaces with exactly the methods the
  renderer calls (121 at the fork). `gvk_commands.h`, `gvk_memory.h`, `gvk_bindless.h`, `gvk_raytracing.h`,
  `gvk_present.h`, `gvk_caps.h`, `gvk_interop.h`: what few callers ask of the device beyond them, a subject each.
  `vk_api.h`: how the device is made. All of them under the names of `gvk`.
- **One sample.** An image of the core has one sample a texel: a description that asks for more is refused, the views have no
  multisampled kind, and neither a pipeline nor its line in the journal says a count. The mask of samples and alpha to
  coverage are states of a draw as before.
- **What the device can do** is asked for by its name in `gvk_caps.h`; a question the answer of which is the same on every device
  has no call.
- **Objects.** `gvk::Object` is the root: `AddRef` / `Release`, intrusive count. No `IUnknown`,
  no `QueryInterface`, no interface identifiers, no private data by GUID. A cast that
  `QueryInterface` did becomes a typed accessor of the object (`Resource::AsTexture2D()`).
- **Names.** Made by rule from the ones of DirectX the renderer was written in, and reviewed by hand:
  - `ID3D11Texture2D` -> `gvk::Texture2D` (interfaces: the prefix dropped),
    `ID3D11DeviceContext` -> `gvk::Context`, `IDXGISwapChain` -> `gvk::SwapChain`,
    `ID3DBlob` -> `gvk::Blob`;
  - `D3D11_TEXTURE2D_DESC` -> `gvk::Texture2DDesc` (structures and enumeration types: Pascal
    case);
  - `D3D11_BIND_SHADER_RESOURCE` -> `gvk::BIND_SHADER_RESOURCE` (enumerators and constants: the
    prefix dropped, unscoped, so flag arithmetic stays as written);
  - `DXGI_FORMAT_R8G8B8A8_UNORM` -> `gvk::FORMAT_R8G8B8A8_UNORM`;
  - the 210 aliases the shared tree had for these types resolve to the same `gvk` names and
    are gone;
  - the Direct3D 9 vertex vocabulary (`D3DVERTEXELEMENT9`, `D3DDECLTYPE_*`, `D3DDECLUSAGE_*`,
    `D3DFORMAT`, `D3DCOLOR`, FVF bits) -> `gvk::VertexElement`, `gvk::DECLTYPE_*`,
    `gvk::DECLUSAGE_*`, `gvk::LegacyFormat`, `u32`, `gvk::FVF_*` in `gvk_vertex.h`.
- **Results.** A call answers `gvk::Result` (`Core/gvk_result.h`): `Ok`, the two that are no failure
  (`NotReady`, `Occluded`), and the failures below zero; `gvk::Failed`, `gvk::Succeeded` and
  `gvk::Text` read it. `HRESULT` stands in the files that speak to COM alone.
- **Adapters and modes.** Adapter and output enumeration reads Vulkan physical devices and the
  Win32 display API; no DXGI factory.
- **Namespace.** Public names live in `gvk`; the implementation in `gvk::impl`. `xrvk` and
  `xrnative` are gone.

### 5.3 Step B: the parts that become Vulkan-shaped

Each is a task of its own with a measurement before and after; none is taken on faith. The passes and the
rate image are done (B1); whole pipeline states were not taken, their premise did not hold (B2,
`docs/dead-air/history/VULKAN_PROGRAM.md`): what a pass fixes is its program, and the state objects stay apart.

| Part | Direct3D 11 form before | Form after | Why |
|---|---|---|---|
| Passes | `OMSetRenderTargets` + `Clear*`, the core guesses load and store operations and queues clears | `Context::BeginPass(desc)` / `EndPass()` with the attachments, load, store and clear values said by the caller | the guess is the source of the pending-clear and hazard code; a pass said outright is a rendering begun once |
| Pipelines | four state objects, shaders and a layout hashed at every draw | a program made once per set of shaders (`gvk::Program`) that has the layout and the hash of its stages; the state objects, the formats and the topology are hashed over it when one of them changes | a change of the pass works out neither a layout nor what the shaders are |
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
    stage (the simulation's on the game thread, the render submission's on the recording thread), and `VK_NV_low_latency2` describes them as given by the simulation and the render
    threads; held until the present returns, a marker would stall the simulation behind a
    present that waits for the frame queue. The chain a marker names is alive: a swap chain is
    made again only on the game thread, once the recording thread has caught up and the submit thread is drained;
  - AMD FSR's runtime writes three components into a four-component storage image
    (`rw_output`, a compute shader of the prebuilt `amd_fidelityfx_framegeneration_vk.dll`;
    checked 2026-12-10 with FSR SDK 2.4.0, frame generation 4.0.2). The SPIR-V is AMD's and
    the alpha of that image is not shown; it goes away with a runtime that writes four;
  - at the game's exit, objects of others still alive when the device goes (checked 2026-12-10):
    three semaphores of AMD FSR frame generation's swap chain, which the runtime keeps although
    its context and its chain were destroyed through its own calls, and the overlay of RivaTuner
    Statistics Server's Vulkan layer (a render pass, two pipelines and their descriptors), when
    it runs. The engine itself leaves none (counted 2026-12-20).
  With its frame generation on, that runtime receives the presented image in
  `SHADER_READ_ONLY_OPTIMAL` (`SwapChainProvider::ReadsPresentedImage`: its own passes compose
  it) and makes its composition pipelines with a static line width of 0, which the device's
  `wideLines` allows.

### 5.5 A card that hangs or is lost

A lost device cannot be made again under the game: it ends, and the log says why (`Core/vk_diagnostics.cpp`). The
first call that answers `VK_ERROR_DEVICE_LOST` (`Device::ReportLost`) writes the account and only then sets
`Device::lost`, which the engine ends the game by, so the report of the crash holds it. A wait of ten seconds
(`Device::WaitFor`) writes the first two parts of it once, while the card may still go on.

- **The queues**: how many submissions of the frames and of the uploads finished.
- **The passes** the card began and did not finish, and the last one it finished. A scope of
  `gvk::UserDefinedAnnotation` - `PIX_EVENT` and `CGpuTimerScope` - has a number; the card writes it where the scope
  begins (top of the pipe) and where all of it is done (bottom of the pipe) into coherent system memory
  (`VK_AMD_buffer_marker`, which NVIDIA offers too), and `xraccount::ScopeTrail` keeps the names of the last 4096. A
  scope that never ran has no mark and is not named. A name is a literal: it goes through the command stream as a
  pointer.
- **Which scopes**: those of the frame's own list, four deep (`ScopeTrail::kMarkedDepth`): a pass and its parts, down to
  one cascade of the sun. A list recorded on the side - a lamp's shadow map, a cascade's casters - has no marks: it runs
  inside a scope of the frame that has, `SHADOWED_LIGHTS` or the cascade's. So the number of marks does not grow with
  the lamps. A marked scope costs two writes of the card and two entries of the command stream; the other scopes cost
  neither. **`-vk_no_marks`** leaves the marks out: that is how their price is measured, with `r__gpu_log` and the time
  of the recording thread on one saved place with the weather held still, runs with the key and without it in turn.
- **The driver's account** (`VK_EXT_device_fault`): its description, the addresses of the fault with the precision
  they are known to, its codes. The driver's own dump is not asked for.
- **What an address is**: the buffer that stands there, and the last one that stood there with the number of frames
  since it was given back (`Device::census`, `hostBuffers` for the pages the processor writes, `gone` for the last
  512). A buffer goes by its engine name, else by the program and offset that created it. Images have no address in
  the table.

The start log says which of the two extensions the driver has; without one its part is a line that says so. What is
kept and how an address is matched is `Core/device_account.h`, tested without a card (`GrizzlyTests card`).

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
  shift is not used. The layer's renumbering pass is gone.
- **Reflection from SPIR-V** (`Shader/gvk_spirv_reflect.*`, the project's own reader): resources
  (name, class, register, dimension, array size), constant buffers (members: name, offset,
  size, rows, columns, elements, type), the stage's inputs and outputs by semantic, the compute
  group size, the abilities a module asks for. The constant tables of the render code are built
  from it; `ID3D12ShaderReflection` and the alias layer over it are gone.
- **Container v2**: header, stage, entry, reflection block, SPIR-V. Cache directory of its own.
- **The pack.** Every permutation the list of options declares (`Shader/gvk_shader_options.inl`), compiled
  without a game by `GrizzlyShaders` and named by what the shader reads (`SHADERS.md` section 6).
- **Gate.** For every shader of the pack the project's reflection of the stored SPIR-V equals
  the reflection the present container was built from: names, registers, offsets, sizes.

## 7. Images

`Image/` is the Vulkan renderer's image library (it replaced DirectXTex and WIC):

- a DDS reader (legacy and DX10 headers; 2D, cube, volume, arrays; every format the game ships)
  that describes a file in place, so a texture is uploaded from the mapped file;
- mip chain generation with the filter the renderer asked DirectXTex for;
- block compression where the renderer bakes (the vegetation bakes, the cloud map, the built
  textures), by a permissively licensed encoder vendored under `Externals/`;
- writers for the screenshot formats (JPG, PNG, TGA, DDS).

Proof (2026-12-09, `IMAGES.md` section 5): every DDS of the game parsed to the description DirectXTex gave, compared
over the whole texture tree; a baked or captured picture matched the former one within the encoder's error. The
check tool went with DirectXTex in 1.7.0.

## 8. Math and small dependencies

DirectXMath (287 sites in 11 files) became the engine's own vectors and matrices plus
`Core/gvk_simd.h` where the code needs four-wide arithmetic (`MATH.md`). NVAPI's 12 sites became Vulkan
device and driver properties; one use came back with DLSS frame generation, which loads `nvapi64.dll` at
run time to tell the GeForce RTX 20 and 30 it unlocks and to read the driver's version (`da_streamline.cpp`,
the one unit the gates let name NvAPI). AGS, DirectStorage, `d3dcompiler`, `dxguid`, `dxgi`,
DirectXTex and DirectXMath left the link line of the module, and in 1.7.0 the repository. Streamline,
FidelityFX and XeSS stay: each is used through its Vulkan interface.

## 9. The engine

- **Splash** (`xrEngine/grizzly_splash.cpp`): drawn without a graphics device.
- **Loading presenter** (`xrEngine/da_loading_presenter.cpp`): the engine keeps its interface;
  the picture is made by a backend the renderer provides, in the core: its
  own thread composes the layers (picture, animated picture, video frames decoded to system
  memory, shader, HTML drawn once) on the renderer's device, reads the frame back and gives it
  to a window of its own through GDI, 60 times a second (2560x1440: 7 ms a frame, most of it
  waiting): the game's swap chain is the only one of the device, since a second one takes the
  low latency mode away from NVIDIA's driver (`../VULKAN_RENDERER.md`, section 7.1). It submits
  to a graphics-family queue kept for it (`DeviceCreateInfo::loadingQueue`,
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
  with no lock held, and nothing on its queue waits for a window: a queue that stops stops every
  wait for the device with it. A presenter that has not gone round its loop for 2 s counts as not shown:
  the game draws its loading screen itself. The hang watchdog logs the presenter's stack like
  every thread's.
- **One renderer.** It is a part of the program, and its hardware test runs at the start
  (`Deferred/xrRender.cpp`); without an adapter it can run, the game says so in a window and ends
  (`../VULKAN_RENDERER.md`, section 1). Before the fork the process held all three renderer
  modules whatever the choice, and `d3dcompiler_47.dll` with them.
- **The crash report's memory figures** (`xrCore/Debug/CrashReport.h`) come from the active
  renderer through a provider it registers (Vulkan: the memory budget extension's figures, kept
  current by the core); without a provider the report has none.
- The process creates no Direct3D device and loads neither
  `d3d11.dll` nor `dxgi.dll` on its own account (a vendor library, the graphics driver and
  Windows load what they like; `tools/vulkan_native/modules_gate.py` tells them apart).

## 10. Gates

Gate 1 is the check `layers` of `tools/check.py`, gates 2 and 3 `no_directx`, gate 4 `no_directx_running`; a wave is done when
its gates pass.

1. **Names.** No DirectX identifier in the code of `src`, comments apart: `ID3D*`, `IDXGI*`, `D3D11_*`, `D3D10_*`,
   `D3D12_*`, `D3D_*`, `DXGI_*`, `D3DX*`, `D3DFMT_*`, `D3DDECL*`, `DirectX*`, `NvAPI_*`, `IWIC*`, `ComPtr`, `__uuidof`,
   `IID_*`, `USE_DX11`, `XR_VULKAN`, `XR_NATIVE`. `NOT_DIRECTX` of the check names the files that may: the shader compiler's
   COM interface (`dxcapi.h`), the first picture and the films, which the system decodes, and `da_streamline.cpp`, which asks
   NvAPI which card DLSS frame generation has.
2. **Headers.** No translation unit of `xrVulkanCore`, `xrVulkanShader`, `xrVulkanImage` or
   `xrRender` depends on a DirectX header (the dependency list ninja keeps): `d3d*.h`,
   `dxgi*.h`, `D3DX*`, `DirectX*`, `wincodec.h`, `nvapi*.h` (but in `da_streamline.cpp`),
   `amd_ags.h`, `dstorage*.h`.
3. **Imports.** `xrEngine.exe` imports none of `d3d11.dll`, `dxgi.dll`, `d3d12.dll`,
   `d3dcompiler_47.dll`, `dxcompiler.dll`, `dxil.dll`, `nvapi64.dll`, `amd_ags_x64.dll`
   (`dxcompiler.dll` and `nvapi64.dll` are loaded at run time, where they are needed).
4. **Modules at run time** (`tools/qa/vulkan/Check-Modules.ps1`, which runs
   `tools/vulkan_native/modules_gate.py` on the stand's process once the reference save draws).
   For every DirectX module the process holds it names the loaded modules that import it and
   the engine's own modules whose bytes hold its file name; the gate fails when a module of the
   engine does either. NVIDIA's `nvapi64.dll` is no DirectX module and may be in the process.
5. **Parity.** `tools/qa/Compare-Frames.py` over lossless frames of the pinned scene: the new
   build against the references of the build before the wave, inside the spread the references
   have among themselves.
6. **Speed.** The reference scene in the player's mode (`tools/qa/vulkan/Measure-PlayerView.ps1`, ray tracing and the
   GPU log off): one Vulkan run against the DirectX 11 figure fixed on 10.12.2026 (35.9 FPS), the last one taken
   before the DirectX renderers were removed.
7. **Features.** One run each on Vulkan: ray tracing at the highest quality, DLSS, FSR, XeSS,
   frame generation; each prints its state line and draws a frame.
8. **Validation.** One run of the reference scene with `-vkdebug`: no error but the accepted
   ones of section 5.4.

## 11. Speed

The frame of the reference scene on 2026-12-08, before the speed work, milliseconds on the graphics card, the
engine's own timers (`r__gpu_log`; 99.8 % of the frame is named since task P0). The ray traced ambient occlusion ran
in this sample (`r__rtao 1`); switched off, as the reference scene has it, it takes about 1.5 ms off the frame
(occlusion and the acceleration structure).

| Part | ms |
|---|---|
| frame | 28.9 |
| vegetation: trees | 4.95 |
| vegetation: shrubs, grass, grass generation, bending | 4.45 |
| sun: shadow maps of the three cascades | 3.13 |
| sun: accumulation of the three cascades | 2.71 |
| geometry buffer (static 1.39, dynamic 0.27) | 1.72 |
| lights (shadow maps 0.43, volumes 0.87) | 1.47 |
| volumetric cloud march | 1.59 |
| ambient occlusion (ray traced) | 2.48 |
| acceleration structure | 0.35 |
| forward (the barrel fire: simulation 1.56, drawing 0.92) | 2.59 |
| first combine pass | 0.69 |
| post (sun shafts 0.52), bloom, anti-aliasing, reflections | 1.94 |
| the rest (ripples, rate image, cloud map, after the frame) | 0.9 |

The scene is vegetation: a third of the frame. The target was a frame of about 21.9 ms with the ray traced
occlusion off, 20 % shorter than DirectX 11's 27.4 ms in the same pair of runs. The order of work:

1. **Vegetation** (9.4 ms): what the trees' 5 ms are made of (geometry buffer, shadow passes, overdraw of
   alpha-tested leaves), then the cheapest way to draw the same leaves: a depth pass that settles alpha
   once, occlusion against the depth pyramid, generation of grass only when its input changed.
2. **Sun** (5.8 ms): the far cascades refreshed in turn with the swaying vegetation still moving in them;
   the three accumulation passes as one.
3. **What Vulkan lost to DirectX 11 for no reason of the picture**: the static geometry buffer (+0.45 ms),
   trees (+0.55 ms), shrubs and grass (+0.85 ms), the fire's simulation (+0.3 ms): shader code compared
   instruction for instruction, sampler state, the SPIR-V optimiser's performance passes.
4. **The fire's simulation** (1.6 ms for one barrel): the pressure solve at the rate its picture needs.
5. **Overlap**: compute work (grass generation, the simulation, occlusion) on the compute queue while the
   shadow maps are rasterised, where the measurement shows a gain on the reference card.

Rules: a change keeps the picture or is offered as a preset choice; nothing is hidden or thinned for a
fraction of a millisecond; a number is taken in runs of the build before and the build after in turn, the card
at its limit.

## 12. Vendor features on Vulkan

| Feature | Way | State |
|---|---|---|
| Ray tracing | ray queries in the lighting shaders, acceleration structures in the core | present, kept |
| DLSS, Reflex | Streamline's Vulkan interface | present, kept |
| FSR upscaling and frame generation | FidelityFX SDK, Vulkan backend | present, kept |
| XeSS | XeSS SDK, Vulkan | present, kept |
| DLSS frame generation | Streamline (`da_framegen_dlss_vk.cpp`); on the GeForce RTX 20 and 30 with `Externals/mfg-unlocker` | present, `VULKAN_RENDERER.md` section 7.1 |
| Variable rate shading | `VK_KHR_fragment_shading_rate`, the rate image an attachment of the pass | present; step B makes it a pass attachment |

## 13. The DirectX renderers

`xrRender_R4` (DirectX 11) and `xrRender_R5` (DirectX 12) were frozen while this work ran and removed in 1.7.0 with
the shared tree they were built from, the engine's Direct3D 11 splash and presenter code, and the libraries only they
used. The Vulkan renderer is the game's one renderer (`../VULKAN_RENDERER.md`, section 1).
