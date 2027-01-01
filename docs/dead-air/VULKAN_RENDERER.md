# Vulkan renderer (R6)

The game's one renderer: `src/Layers/Vulkan`, a part of `xrEngine.exe` (a module of its own, `xrRender_R6.dll`, until
1.7.0). It shipped beside the DirectX renderers
in 1.6.0 (16.10.2026), got its recording thread and a source tree of its own in 1.7.0 (`vulkan-native/ARCHITECTURE.md`),
and is the only renderer from 1.7.0 on: the DirectX 11 (`xrRender_R4.dll`), DirectX 12 (`xrRender_R5.dll`) and OpenGL
renderers are removed. The documents of its features are in `render-features/`.

## 1. Requirement and decisions

- **Vulkan 1.3.** The engine installs the renderer at the start (`Deferred/xrRender.cpp`), and its hardware test,
  `gvk::ProbeAdapter` (`Core/vk_device.cpp`), looks for an adapter that can run it: a Vulkan 1.3 loader (`vulkan-1.dll`,
  loaded at run time) and a device with dynamic rendering, synchronization2, timeline semaphores, host query reset,
  scalar block layout, BC textures, format-less storage images, buffer device addresses and 64-bit integers in
  shaders. Every buffer has an address (`gvk::BufferAddress`), and a compute pass may read tables by it. In practice that is NVIDIA GeForce GTX 750 and
  newer, AMD Radeon RX 400 and newer and Intel HD Graphics 500 (6th-generation Core) and newer, each with a current
  driver. Left out: NVIDIA Kepler, AMD GCN 1-3, Intel before Skylake and very old drivers; remote desktop sessions and
  virtual machines usually offer no Vulkan.
- **The start window.** Without such an adapter the game shows one window before anything else
  (`xrEngine/renderer_required.cpp`, `renderer_vulkan_required`), in Russian or English by the system's language: the
  graphics cards Windows lists, the probe's reason, the advice to update the driver from the card maker's site and the
  cards that are supported. A device that fails after the game's window is up (no swap chain) gives the same window,
  the game's own hidden first. The game then ends. When the renderer's
  shaders are missing, the window says that the game files are damaged and asks for a reinstall
  (`renderer_files_damaged`).
- **No choice of renderer.** The Video options have no Renderer row. The `renderer` command is fixed to `renderer_r6`
  (token id 8: scripts compare renderer ids, and every id from 4 up takes the R3+ paths) and is never saved; a
  `renderer` line of an older user.ltx or a script asking for another mode changes nothing, and the `-r1`..`-r6` keys
  are ignored. The ids of the removed modes (`renderer_r4` 5, OpenGL 6, `renderer_r5` 7) are not offered any more.
- **One render code.** The target `xrRender` compiles `src/Layers/Vulkan/sources.cmake` over the core `gvk`
  (`Core/`), the renderer's own interface on a Vulkan 1.3 device; it names no DirectX type, includes no DirectX header
  and links no DirectX library (the gates of `vulkan-native/ARCHITECTURE.md` section 10).
- **Anti-aliasing is the player's.** `r__aa` (Off / FXAA / SMAA / TAA) is saved; choosing another `_preset` brings that
  preset's (section 22), which the player may change after; an upscaler replaces it while active.
- **Upscalers**: NVIDIA DLSS / DLAA through Streamline's Vulkan path, AMD FSR through the signed Vulkan DLLs of the AMD
  FSR SDK 2.4.0 (`Externals/fidelityfx-sdk`: FSR 4.1 on RX 6000 and newer, FSR 3.1.6 elsewhere), Intel XeSS Super
  Resolution through `libxess.dll` (any GPU with Shader Model 6.4 and DP4a; the device is made with the extensions
  and features XeSS asks for, `DeviceCreateInfo::deviceExtensions` and `deviceFeatures`), the engine's TAA otherwise. Each is a row of
  its own, and they exclude each other (section 5).
  - The DLSS row is hidden when the adapter does not support DLSS (Streamline's `slIsFeatureSupported`), and a saved
    DLSS choice is switched off at the start. Streamline starts with the renderer on every NVIDIA adapter, so DLSS can
    be switched on without a restart (`-no_streamline` skips it).
  - It starts on a thread of its own: `slInit` took a second and a half of every start, most of it NVIDIA's plugins
    looking for updates of themselves. What the instance and the device need from it - the extensions, the features, the
    queues - is remembered beside the pipeline cache (`streamline.ltx`, by the adapter, the driver and the DLLs), so the
    device is made without waiting; only the first start after a change of one of them waits.
    `slInit` makes instances of its own to ask about the adapters. It is called once the game's instance exists, and its
    instances get no implicit layer but NVIDIA's (`VK_LOADER_LAYERS_DISABLE`): an overlay's layer (RTSS, OBS) locks itself
    and calls the loader while the game's swap chain is made, the loader locks itself and calls the layer while an
    instance is made, and the two threads waited for each other for ever.
- **OBS**: its installer registers a capture layer that loads itself into every program that draws with Vulkan, whether OBS
  runs or not. While OBS is not running it is left out of the game (`Platform::leave_idle_capture_out`, before the library
  of Vulkan is loaded, by the layer's own switch `DISABLE_VULKAN_OBS_CAPTURE`): the switch stands for the whole process,
  since NVIDIA's libraries make instances of their own. Game Capture of OBS therefore needs OBS started before the game.
- **Frame generation**: AMD FSR frame generation through the same SDK and NVIDIA DLSS frame generation (2x to 6x)
  through Streamline (section 7).
- **The FOV is vertical.** `Device.fFOV` is the vertical angle (`build_projection_HAT`, `_22 = cot(fov/2)`); it goes to
  FSR's `cameraFovAngleVertical` and Streamline's `cameraFOV` unchanged.
- **The scene is linear light to its last filter** (`OUTPUT_TRANSFORM.md`): combine_1 exposes it into `generic0`
  (`CRenderTarget::kSceneFormat`, RGBA16F; `generic` and the opaque grab `$user$ssr` too), and the output transform of the
  final pass makes the picture (`da_display.h`: the tone curve, the grade, local exposure, night vision, bloom, the film
  curve, vibrance, gamma, dither). A shader made for a display's colours is converted as it is compiled. The TAA's
  history has 16 bits.
- **The upscalers take it as light, not as a finished picture**: HDR mode, exposure 1, pre-exposure 1 (their other mode
  expects display codes, and DLSS works in eight bits there). DLSS also gets a tagged 1x1 exposure texture holding 1.0;
  without one it runs its own auto-exposure. What a reconstruction overshoots the final pass cuts at zero and at the
  scene's peak.
- **Ray tracing** (the RTX section: reflections, sun shadows, occlusion, global illumination, the lamps' shadows) by
  inline ray queries in compute passes (section 8, `render-features/raytracing.md`).
- **Low latency** without frame generation too: NVIDIA Reflex and its PC latency stats through Streamline's Vulkan path
  (`VK_NV_low_latency2`), AMD Anti-Lag 2 through `VK_AMD_anti_lag` (section 9).
- **Model geometry keeps the stock OGF** (measured 11.12.2026, `l01_escape`, rig of section 11): the level's
  vertex and index buffers are 110 MB of the 7 GB the process holds after the load and are read in 0.33 s of a
  load of some 25 s (the trees and bushes of that build, generated at level load, took 18 s of it); the models are 1.25 GB of the 19 GB of
  archives. A compressed form (meshoptimizer's codecs, quantised vertices, meshlets) would save at most half of
  that disk and a tenth of a second, while every player downloaded the models again and every reader of the
  models read a second form for good. Meshlets have no consumer: the renderer draws through vertex shaders.

## 2. The core (`gvk`, details in `Core/vk_layer.h`)

- **Video memory full.** A device resource the driver refuses (`VK_ERROR_OUT_OF_DEVICE_MEMORY`) goes to a system-memory
  type its requirements allow (`MemoryAllocator::SystemTypeFor`), read by the GPU over the bus; the heap is marked full
  until memory of it goes back, so the driver is not asked again for every allocation (1.6.2: a 2 GB card failed the
  level load, then the render targets).
- **Device and queues.** One graphics queue, a compute queue and a transfer queue where the family exists
  (`-vk_no_async`, `-vk_no_transfer`), two more queues for FSR frame generation's presenter
  (`DeviceCreateInfo::presentQueues`: of the graphics family, or of the compute family where the graphics one has too few, as on a
  Radeon under Linux) and one for the loading screen's presenter (`DeviceCreateInfo::loadingQueue`).
  Creation-time uploads go through the transfer queue. The compute queue carries AMD FSR frame generation; the
  engine's own compute passes run on the graphics queue (section 9).
- **Frames.** One timeline semaphore; three frames in flight (`kFramesInFlight`). Pools, frame memory,
  dynamic buffer versions and deferred releases are tagged with the frame and recycled when its value
  completed. A frame ends at a present; a long run without one (a level load, a bake) ends one for want of memory
  (`EndFrameIfLong`), never while a command list is recorded or waits to be executed (`Device::HoldFrame`), and what it
  wrote stays readable through the next frame, for a draw whose data was written just before.
- **Command recording.** The immediate context records one command buffer, submitted at the engine's
  event query (its throttle point, so the GPU gets the frame's start early) and at Present. Deferred
  contexts record their own command buffers on the renderer's worker threads (sun cascades, rain, HUD
  shadow); `ExecuteCommandList` stitches them in with the layout requirements they collected.
- **Recording thread (1.7.0).** The immediate context the engine sees is a front (`vk_front.cpp`) that writes
  every call into a stream of 32 KB chunks (`vk_stream.h`); a thread of its own runs them on the real immediate
  context, so the barriers, pipelines, descriptor sets and Vulkan calls run beside the engine's thread, which
  pays a few dozen nanoseconds per call (`-vk_no_rthread` records on the engine's thread). The front
  keeps what the engine reads back without waiting: dynamic buffer versions and their CPU pointers (Map with
  DISCARD and NO_OVERWRITE), frame upload memory, and the positions of queries and staging copies - a Map of
  staging data for reading waits for the submission that wrote it, GetData for the query's own. A Get* call,
  a Map that writes staging memory, the native handoff (`BeginNative`), a swap chain resize and the shutdown
  let the thread catch up first. Present is a command too, and the writer stays at most one frame ahead of the
  thread: the engine's per-frame rings and the deferred contexts' pools count on frames ending in turn. An
  object released while a command still names it is buried (`Device::Bury`): destroyed after the chunk handed
  over after its last Release, and only if no binding the thread made since holds it (the engine may release a
  view right after binding it; 1.7.0 QA: without that check the heap broke in the first frames).
  A deferred context records at the moment of the call, so it reads the same versions the writer does: it
  binds and maps a dynamic buffer through the writer's view (`Resource::Version(ahead)`), never through the
  one the thread replays. The engine's shared vertex and index streams are mapped through the front and drawn
  from deferred contexts too (the sun's accumulation is recorded into a cascade's context): bound through the
  thread's view, the quad came from the version of before the last DISCARD until the thread caught up, and the
  sun's light dropped out for two frames in ten (1.7.0 QA, `tools\qa\frame_flips.py`). A version such a context
  makes itself is carried by its command list (`CommandList::renames`, `retired`): the thread takes it as its
  own when the list executes, and what the list replaced is retired there, after the draws that read it.
  The engine's CPU/GPU throttle (`R_sync_point::Wait`) sleeps on the timeline semaphore (`gvk::WaitQuery`)
  instead of polling GetData: a core spinning there took power that a laptop's GPU shares with the processor.
- **State.** Dynamic rendering (a target change ends the rendering, clears fold into load operations),
  extended dynamic state 1-3 and dynamic vertex input where present (`-vk_no_eds3`,
  `-vk_no_vertex_input`), so the pipeline key is the shaders, the attachment formats and the topology
  class. A shader object holds its code and no shader module: a pipeline's stage takes the code itself
  (`VK_KHR_maintenance5`; without it a module lives as long as the pipeline is being made). Pipelines are built
  through graphics pipeline libraries with fast linking (`-vk_no_gpl` for
  whole pipelines) and persist in `appdata/shaders_cache_grizzly/r6/pipelines.bin` (written as a level's precache
  ends and at shutdown, 1.6.2). The pipeline prewarm (1.6.2, `vk_prewarm.cpp`) journals every graphics pipeline
  by content in `r6/pipelines.journal` (the shaders' content hashes, the descriptions of the input layout,
  blend and raster states, the formats, and per pipeline the device's dynamic-state features: another set keys
  the same draws otherwise) and, as the level's shaders were created, the precache starts and ends, builds those
  of this device's features whose shaders all exist in up to 6 jobs of the background through `PipelineCache::Graphics`:
  the states are made again through the device and must hash to what the pipeline had, the libraries compile
  early, the fast link is ready and the optimizer links the optimized one. A driver that faults in that link (seen
  on AMD 26.11.2) costs the session its optimizations, not the game: the fast-linked pipelines stay, and the
  pipeline cache it was in is neither used nor saved any more. A failure is never journalled, a pipeline is stamped
  at a context's first draw with it, and one no context drew for 48 sessions is left out of the next save; the
  release's journal `gamedata/shaders_cache_pack/r6/` is merged in once per device. QA (the meadow without
  `pipelines.bin`): 175 pipelines built by the contexts during the load, 41 with the journal. The layout of a draw and
  the shaders' part of its pipeline's hash come with the program (`gvk::Program`), which a pass has since it was made. A
  context looks its pipelines up in a small direct-mapped table of its own (the device's cache takes a lock), and a
  description equal to the bound pipeline's - program, state objects and their contents - needs no lookup.
  A rate image going away keeps the rendering (it stays attached, the combiner ignores it): a lamp's
  stencil mask and its light pass used to end and begin one twice per lamp.
- **Bindings.** One descriptor set per shader stage, written through an update template, and one for the constants of
  the frame and of the view, which every stage reads and which stays bound from pipeline to pipeline
  (`constant_sets.h`, `vulkan-native/SHADERS.md` section 2); constant buffers are dynamic uniform buffers over the
  frame's memory, as many as the device has room for, so constants written again only move an offset. Sets with the
  same contents are reused across frames: a context finds them by content (`descriptor_sets.h`), and what is released
  meanwhile costs the other sets nothing. The handle of a dead view, sampler, buffer or acceleration structure is
  destroyed 62 frames after the card was done with it (`Device::DestroyLate`; its memory goes back at once), and a set
  nobody asked for in 60 frames is written anew before it is bound, so a set never names a new object that the driver
  gave an old handle. Such idle sets also take the next contents of their layout: a context holds about as many as it
  used in the last second. Null descriptors (`VK_EXT_robustness2`) stand in for unbound slots.
  What a stage reads stays in its slots from work to work and nothing has to be let go of before it is written: a view
  whose resource the same draw or dispatch writes reads as null there, and the next work reads it again. The backend
  keeps one record of the slots of a list (`SlotBindings.h`), whoever filled them - a pass's texture list, a view set by
  hand (`CBackend::set_Resource`), the samplers of the pass's states - and tells the context right before a draw or a
  dispatch what changed since the last one. A texture list lets go of the slots of the list before it that it does not name;
  a view set by hand stays until its slot is set again. A texture whose view changes (streaming, a slice, a season) moves
  `CTexture::view_epoch`, by which a list bound again knows to look.
- **Fixed states.** A blend, depth or rasterizer state is an object the device makes once for a description and keeps; its
  key is the description packed into a few words (`state_words.h`). A pass brings its three objects, and what the renderer
  changes over them for some draws (a cull mode, a stencil, a write mask, the depth bias of shadow casters) lasts until the
  next pass (`CStateManager`, `EditedState.h`). A changed description becomes an object right before the draw; a context
  remembers the objects of its last changes, so the same change made again takes no lock.
- **Constants.** A constant buffer is no object of the device: `Context::WriteConstants` copies the values into the frame's
  memory and `SetConstants` binds ranges of it, any number of slots and stages in one command. The renderer keeps the
  values of a shader's buffer per context (`ConstantValues`; buffers of one name and layout are one, whatever shaders
  name them) and a backend's `ConstantCache` knows which buffers of the pass changed and what each slot has: right before a
  draw or a dispatch it writes what changed, or what was written in a frame that has ended (`Context::Frame`), and binds the
  slots that differ. A value set again to what it is costs a comparison (`-cb_nocache` writes it anyway, to tell wrong values
  from a missed change). `set_c("name", ...)` looks nothing up by text: the literal is a number (`ConstantName`) in the
  compiled program and the table of a pass has a hash of its names, made while its shaders load (`ConstantNames`). A name
  known only at run time is made with `ConstantName::of`, while loading and never in a frame.
  The table of a pass holds the constants its code reads and no others: the headers a shader includes declare dozens, the
  module says which of them any instruction names (`MarkReadMembers`), and the setups of the rest (time, weather, fog,
  matrices) never run for it. A constant that is declared and not read is as missing as one that is not declared.
- **Hazards.** Per-subresource layout and access tracking (synchronization2). Each barrier carries the
  last writer's stages as its source and the consumer's as its destination; buffer hazards of a batch
  merge into one memory barrier. A barrier inside a rendering ends it (LOAD keeps the contents). A deferred
  context's tracker (`StateTracker`, `vk_context_ops.cpp`) keeps a record (`Local`) per resource it touches, found by
  one probe of an open-addressed table by the resource's address, its subresources' entry requirement, state and
  touch in flat arrays from the record's base. `Summarize` marks a record whose every subresource was only read in
  one layout (`onlyRead`, with the stages and access that covered it), and `Covered` ends a read the record already
  covers whole there, whatever the resource's number of mips and layers.
- **The device registry.** The devices that finished `Init` stand with their front contexts in a fixed table of
  atomics (`g_ready` in `vk_device.cpp`: `PublishReady` at the end of `Init`, `WithdrawReady` at the start of
  `Shutdown`, both under `g_devicesLock`); `IsLayerDevice` and `FrontOwner`, which every native call of every
  recording thread asks, read it without a lock.
- **Queries.** Occlusion, statistics and timestamp results are read as soon as the GPU wrote them (availability),
  not when their submission ends; an event query completes with its own submission. A statistics query counts the
  command lists executed inside it too: while one was asked for in the last frames, every list counts its renderings.
- **Waits.** A wait that fails completes nothing: only a value the GPU signalled frees what it guarded, a lost device is
  reported from the wait that met it.
- **Memory.** Own allocator with dedicated allocations for render targets; dynamic data in resizable
  BAR memory where available (`-vk_no_rebar`). Blocks of 64 MB; the blocks of one memory type and one kind of contents
  are a pool. Its free ranges hang in bins by size (`memory_ranges.h`, whole grains of 256 bytes), and a request takes
  the tightest range of the first bin with room, so the large ranges stay whole for the large resources and a search
  does not grow with the blocks. The driver is asked for a block, and given it back, outside the allocator's lock: only
  a thread that found no room in the same pool waits for it. What a context writes for one frame (constants, tables,
  staging copies) lies in host-visible buffers of 32 MB that every context shares: it takes a piece of 512 KB or more,
  tagged with the frame, and fills it from the start. The buffers stay from frame to frame, so a descriptor set that
  names one does too; one nothing has used for 600 frames goes back to the driver. What holds the memory is section 13.
- **Memory shared by turns (`vk_transient.cpp`, `CreateTransientHeap`).** Textures the renderer places over one another
  in one allocation. One takes its bytes by being used while it does not hold them, in the order of the commands:
  whoever held some of them loses its contents, and the new holder's first barrier goes from no layout and waits for
  the last work on those bytes. A memory barrier goes with it for what the earlier holders wrote: a barrier of an image
  covers the writes through that image, and the drivers of Radeon cards keep to that (the colour caches of GCN cards lie
  beside the L2, so what a compute pass or a copy left there is written over the next target and its compression data). What is bound of a texture that lost its bytes reads as zeros, and the log names once a
  texture that is read out of its turn, or used in a pass of the frame (`SetFramePass`) that its place was not planned
  for. A texture gives its share back when the card is done with it, the memory goes with the last of them.
- **Native API.** What Direct3D 11 had no word for, in a header for each subject: indirect draws with a GPU count,
  push constants and compute sections (`gvk_commands.h`), persistent staging pointers, the video memory budget, textures
  that share memory (`gvk_memory.h`), bindless arrays (`gvk_bindless.h`), acceleration structures (`gvk_raytracing.h`),
  the presents (`gvk_present.h`), and the image/command buffer handoff an SDK records on (`gvk_interop.h`:
  `PrepareNativeImage`, `BeginNative`, `EndNative`, `GetNativeDevice`). The device is made by `vk_api.h`.
  `RunNative` runs a piece of work where the immediate context's commands are recorded, in their order: on the
  recording thread when the engine writes ahead (the call returns at once, and what the work refers to must live
  until it ran), else on the calling thread; the work gets the context the native calls take there without waiting
  for the stream. `BuildAccels` builds several acceleration structures in one command.

## 3. Shaders

- **HLSL to SPIR-V.** Every shader is HLSL compiled by DXC straight to SPIR-V (`Shader/gvk_shader_compile.cpp`,
  `-spirv -fspv-target-env=vulkan1.3 -fvk-use-dx-layout`, D3D's base vertex/instance and `SV_Position.w`, register
  classes shifted apart); `dxcompiler.dll` is loaded on the first compile, and a shader found in the shipped pack never
  loads it. What the render code needs of a shader (resources, constant buffers, inputs and outputs, the group size) is
  read from the SPIR-V by the project's own reflection and stored in container v2 (`vulkan-native/SHADERS.md`).
- **Defines.** `GRIZZLY_SPIRV` (every compile), `GRIZZLY_VULKAN` and `GRIZZLY_DXC` (every engine shader,
  `Backend/da_dxc.cpp`). Where the device has them, engine shaders take the wave path (`GRIZZLY_WAVE_LANES`, the
  subgroup size); `-dxc_plain` compiles them without it, into a cache folder of its own, and `-dxc_debug` embeds debug information.
- **What DXC's SPIR-V path does worse, and how the shaders avoid it** (measured on the pinned scene of
  section 10):
  - A byte address buffer's `Load4` / `Store4` becomes four 32-bit accesses. `da_raw_buffer.h` gives the
    same storage buffer a `uint4` view (`<name>_v4`, bound to `<name>`'s register by the layer) for the
    16-byte records: the grass generation 2.25 -> 2.13 ms.
  - The SPIR-V path does not unroll a loop with constant bounds on its own. Hot loops carry `[unroll]`: the
    extreme shadow filter summed its 11x11 weight table per pixel in a loop (sun 3.16 -> 2.90 ms).
- RWTexture formats: storage images take the view's format (`-fspv-use-unknown-image-format`); a shader
  with image atomics compiles again with its HLSL types' formats.

## 4. Presentation

- The frame renders into a layer texture behind `GetBuffer(0)`; Present submits the frame, acquires a
  swap chain image and copies into it, so only that copy waits for the display.
- The colours of the chain follow the buffer's format: 8 bits are sRGB, R10G10B10A2 is HDR10, RGBA16F is scRGB
  (`gvk::CarriesOutput`; `OUTPUT_TRANSFORM.md`, section 4). With an HDR output the frame is drawn into a half float target
  and its last pass fills the buffer.
- Three images. Vsync (`rs_vsync`): FIFO for On, FIFO_RELAXED for Adaptive where the surface has it,
  IMMEDIATE (else MAILBOX) for Off; `VK_EXT_swapchain_maintenance1` switches between FIFO and IMMEDIATE
  per present without a new chain (FIFO_RELAXED switches with nothing, so a change recreates it).
- Pacing (`Core/present_pacing.h`): with `VK_KHR_present_wait` a vsync'd present waits for the previous present to
  reach the display while frames keep up with the refresh (SDL's rate of the window's display, told by
  `gvk::SetRefreshRate`), for the one before it while they come slower
  (`-vsync_strict`: always the previous one).

## 5. Upscalers

- **DLSS** (`da_upscaler_dlss.cpp`, `da_streamline.cpp`): Streamline's Vulkan integration by manual
  hooking. Before the instance exists `slGetFeatureRequirements` gives the extensions, the 1.2/1.3
  features by name and the extra queues (`gvk::ExternalRequirements`); after the device
  `slSetVulkanInfo`; the swap chain calls and image creation go through `sl.interposer.dll`'s exports.
  Resources are tagged as image, memory, view and layout. The reactive mask is R16F (Streamline's Vulkan
  format table has no R8_UNORM). The evaluate runs through `gvk::RunNative` on the recording
  thread, so the engine's thread does not wait for that thread each frame; an evaluate that fails is reported by the
  next one, a frame late. Every call Streamline does not state thread safe - the evaluate, the feature's options and
  optimal sizes, its release, Reflex's options - is made under one lock (`da_streamline_serial`): the engine's thread
  asks the others while the recording thread evaluates. On Linux (`da_upscaler_dlss_ngx.cpp`, `da_nvidia.cpp`) NGX is
  called without Streamline and gets the same inputs, exposure, qualities and models: it names its extensions before the
  instance and the device are made, starts once the device is there, and the feature is created by the first evaluate, on
  the recording thread.
- **FSR** (`da_upscaler_fsr_vk.cpp`, `da_ffx_vk.cpp`): `amd_fidelityfx_loader_vk.dll` beside the executable (it picks
  `amd_fidelityfx_upscaler_vk.dll`'s FSR 4.1 or 3.1.6), on Linux FSR 3.1.6 built into the program, an ffx-api upscale context on the layer's device, dispatched
  on the immediate command buffer between `BeginNative` and `EndNative`. ffx-api resolves extension aliases of core
  entry points (`vkGetBufferMemoryRequirements2KHR`) that a 1.3 device without those extensions answers null for, so
  it gets a resolver that falls back to the core names and stubs the debug labels.
- **XeSS** (`da_upscaler_xess.cpp`, `da_xess.cpp`): Intel XeSS Super Resolution 2.0.2 (Intel XeSS SDK 3.0.2) through
  `libxess.dll`'s Vulkan interface, in the same slot and with the same input as FSR: eight qualities from Native AA to
  Ultra Performance, the reactive mask as its responsive pixel mask.

The render code around the upscale slot (sections 5.1-5.6) is the same for the three and for TAA.

### 5.1 Sizes

- `Device.dwWidth/dwHeight` = display (swap chain); `Device.dwRenderWidth/dwRenderHeight` = render size, from the
  active upscaler's quality ratio (FSR ratios 1.0/1.5/1.7/2.0/3.0; DLSS from `slDLSSGetOptimalSettings`), even-rounded,
  min 64, equal to the display when no upscaler is active. The renderer owns it: `CRenderDevice::SelectResolution`
  resets it to the display size only when the display size changes.
- Render-size targets: G-buffer (`rt_Position`, `rt_Color`, `rt_Accumulator`, `rt_Generic_2`), scene depth
  (`rt_Render_Depth`, split from `rt_Base_Depth` when the sizes differ), `rt_Generic_0/1`, `rt_Generic`, `rt_SSR`, AO
  targets, clouds (half render), sun shafts, SMAA/TAA targets, velocity, reactive, `rt_depth_copy`. Those that hold
  something for a part of the frame only lie over one another (section 13).
- Display-size targets: `rt_Base` (back buffer; with an HDR output a target of its own, and `rt_Output` the back buffer), `rt_Base_Depth`, `rt_Upscaled` (RGBA16F, storage), the combine_2
  output `rt_PostDisplay` for the post-process pass when upscaling or with an HDR output, `rt_ui` (PDA canvas), screenshots.

### 5.2 The upscale slot

Frame order with an upscaler active (without one, the same order without the upscale): G-buffer → lights →
combine_1 → SSR grab → puddles → forward (water, particles, glass, rain) → volumetric combine → bloom
build (render res) → distortion mask (render res) → sun shafts (render res) → **reactive mask + upscale (generic0 →
rt_Upscaled)** → **depth upscale** (render depth → `rt_Base_Depth` by nearest sample, for lens flares, tracers, UI) →
combine_2 at display size (reads `rt_Upscaled`; G-buffer, distortion mask and bloom by UV) → lens flares → UI.
combine_2 draws into the back buffer itself; while a post-process effector has a value that changes a pixel, and on every
frame when the post process is a mod's in the original's form (`u_need_PP`), it draws into `rt_PostDisplay` (without an
upscaler and in sRGB `rt_Color`) and `phase_pp` takes the picture from there to the back buffer before the UI. A pass that rewrites the whole frame (sun shafts, FXAA, SMAA, TAA) draws into
`rt_Generic` and the two targets exchange their images (`CRT::swap_surface`): nothing is copied back, and
`$user$generic0` stays the scene's name. For a shader of a mod's that states no light (`OUTPUT_TRANSFORM.md`, section 3) the
scene is drawn once more the same way, in display colours, and led back after it (`CRenderTarget::scene_for`); its last pass over
an upscaler's output reads a copy, `rt_Upscaled_display`, and its water `rt_SSR_display` and `rt_Traced_display`. None of these
targets is there without such a shader. Screen-space overlays (visor drops and water, lens dirt, grain, chromatic aberration,
dither, gamma) therefore never reach an upscaler's history. Binders: `pos_decompression_params2` = render size
(G-buffer addressing, `Load(int3(tc*xy))`), `screen_res` = the bound target; post shaders that address the G-buffer
by pixel position convert through `tc * pos_decompression_params2.xy`.

### 5.3 Jitter

- Halton(2,3) (`Deferred/Base/da_temporal.cpp`): with an upscaler `max(8, ceil(8 * (display/render)^2))` phases, with
  TAA alone 16; the offset in render pixels in [-0.5, 0.5]. Active when TAA or an upscaler is active and no menu PP is
  up; otherwise 0.
- Applied to the main-view projection handed to the contexts (`SetCacheXform`), the HUD projection
  (`hud_transform_helper`) and the Z-prefill projection; never to `Device.mProject` (it drives cascade fitting,
  culling, gameplay). Light-volume passes that set `Device.mProject` again use the jittered main projection. Shadow
  maps, the rain map and the HUD shadow keep their own unjittered projections.
- Position reconstruction: `pos_decompression_params.xy += jitter_px * params.zw` (the binder folds the offset in).

### 5.4 Motion vectors

- `rt_Velocity` R16G16_FLOAT, render size: `NDC(current, unjittered) - NDC(previous, unjittered)`, NDC y up, camera
  motion included.
- G-buffer MRT slot 2 (packed G-buffer, `GBUFFER_OPTIMIZATION`); every `deffer_*` pixel shader writes it; velocity is
  always compiled in, the target is bound only while the vectors are drawn.
- Names (`shaders/r3/da_velocity.h`): the VS fills `hpos_cur`/`hpos_prev` (TEXCOORD7/8 of the `v2p_`/`p_` structs),
  the PS writes `O.velocity = da_velocity(I.hpos_cur, I.hpos_prev)` (`f_deffer`; `pack_gbuffer` defaults it to 0).
  Constants, per draw through `R_xforms`: `m_VP_nojit`, `m_VP_prev` (the HUD's pair inside `hud_transform_helper`),
  `m_WVP_nojit`, `m_WVP_prev`, `m_W_prev`; skinned: the previous position as `POSITION1` (section 17). C++:
  `da_vp_nojit/da_vp_prev/da_hud_vp` (`Render/da_temporal.h`), `R_xforms::set_W_prev` for movers,
  `CRenderTarget::velocity_ready()` for readers. QA view: `r__motion_vectors 1` (runtime; draws the vectors even
  without TAA).
- Per-object previous transforms: static (identity world, previous VP), dynamic models (`m_W_prev` per draw),
  skinned models (the vertex in the previous frame's pose, section 17), trees and
  grass (previous values of every wind uniform, evaluated twice in the VS), HUD (previous HUD VP), water (the
  displaced surface, separate velocity pass, `r4_rendertarget_phase_sky_water_velocity.cpp`), sky (analytic
  reprojection at far distance), particles and transparents (none: they go into the reactive mask).
- `da_velocity` clamps to +-16 NDC units: a previous w just above zero would overflow the 16-bit target to infinity,
  which the temporal resolvers keep in their history.
- Everything that feeds the vectors keys on the vectors being drawn (`velocity_ready()`,
  `da_motion_vectors_active() || r__motion_vectors`), not on TAA or an upscaler running: frame generation and the
  traced effects read them too. The sky pass finds the sky by position z == 0, so `rt_Position` is cleared on every
  preset while the vectors are drawn.
- Scale for the SDKs: FSR `motionVectorScale = (-0.5*renderW, +0.5*renderH)`; Streamline `mvecScale = (-0.5, +0.5)`,
  `cameraMotionIncluded = true`, `depthInverted = false`.
- History reset: level load, a camera jump of more than 25 m in one frame (`camera_cut` of
  `engine_gathered_frames`), menu → game, a resolution or upscaler change.

### 5.5 Reactive mask

`rt_Reactive` (R16F, render size), from the opaque-only copy (`rt_SSR` grab before forward) against the final
pre-upscale colour: transparents, particles, rain, fire, glass and water get high reactivity. FSR's `reactive`,
Streamline's `kBufferTypeBiasCurrentColorHint`, XeSS's responsive pixel mask.

### 5.6 Mip bias

While an upscaler is active the scene samplers get `log2(render/display) - 1` added to `r2_tf_mipbias`
(`log2(render/display)` for XeSS, which asks for it; `da_upscaler_mip_bias`); UI and HUD draws after `Render()`
restore the plain bias.

## 6. Console and launch switches

### 6.1 Console

All of them are registered by `Deferred/xrRender_console.cpp`. Token **names** are what user.ltx stores.

| Command | Type | Values | Saved | Notes |
| --- | --- | --- | --- | --- |
| `renderer` | engine token | `renderer_r6` (id 8) | no | fixed (section 1) |
| `r__aa` | token | `st_aa_off` 0, `st_aa_fxaa` 1, `st_aa_smaa` 2, `st_aa_taa` 3 | yes | default `st_aa_smaa`; drives `r2_fxaa`/`r__smaa`/`r__taa` (runtime) |
| `r__fsr` | token | `st_fsr_off` 0, `st_fsr_native` 1, `st_fsr_quality` 2, `st_fsr_balanced` 3, `st_fsr_performance` 4, `st_fsr_ultra_performance` 5 | yes | a value other than off switches `r__dlss` and `r__xess` off |
| `r__dlss` | token | `st_dlss_off` 0, `st_dlss_dlaa` 1, `st_dlss_quality` 2, `st_dlss_balanced` 3, `st_dlss_performance` 4, `st_dlss_ultra_performance` 5 | yes | switches the other two off; forced off at the start when unsupported |
| `r__dlss_model` | token | `st_dlss_model_auto` 0 (default), `st_dlss_model_k` 1, `st_dlss_model_l` 2, `st_dlss_model_m` 3 | yes | the neural network of DLSS; auto is NVIDIA's default for the mode, except on GeForce RTX 20 and 30, where performance takes K for M and ultra performance M for L |
| `r__xess` | token | `st_xess_off` 0, `st_xess_native` 1, `st_xess_ultra_quality_plus` 2, `st_xess_ultra_quality` 3, `st_xess_quality` 4, `st_xess_balanced` 5, `st_xess_performance` 6, `st_xess_ultra_performance` 7 | yes | switches the other two off |
| `r__framegen` | token | `st_fg_off` 0, `st_fg_fsr` 1, `st_fg_dlss` 2, `st_fg_dlss_x3` 3 to `st_fg_dlss_x6` 6 | yes | a value the adapter cannot run falls back to off at the start (section 7) |
| `r__low_latency` | token | `st_low_latency_off` 0, `st_low_latency_on` 1 (default), `st_low_latency_boost` 2 | yes | the low latency mode (section 9); nothing on a card without one; boost is NVIDIA's, on for AMD's |
| `r__hdr_output` | token | `st_hdr_off` 0 (default), `st_hdr_hdr10` 1, `st_hdr_scrgb` 2 | yes | what a display in its HDR mode is given (`OUTPUT_TRANSFORM.md`, section 4) |
| `r__hdr_paper_white` | float 0..500 | default 0 | yes | the white of the picture and the interface with an HDR output, in nits; 0 the display's own |
| `r__hdr_peak` | float 0..4000 | default 0 | yes | the brightest light with an HDR output, in nits; 0 the display's own |
| `r__upscale_sharpness` | float 0..1 | default 0.3 | yes | FSR RCAS; post sharpening for DLSS; the native TAA's contrast-adaptive sharpening in combine_2 (`da_rcas`, after DOOM Eternal's RCAS over its TAA; not over the motion blur or under water) |
| `r__caps` | read-only string | section 6.2 | no | for the menu (`get_console():get_string("r__caps")`) |
| `r__gpu_log` | runtime integer | 0..100000 | no | every N frames the `[gpu]` lines (section 6.3) |
| `r__texload_stats` | call | - | no | the texture loading numbers (section 14) |
| `r__gpu_capture` | call | - | no | a RenderDoc capture of the next frame |
| `r__vram_census` | call | - | no | the video memory by kind and by creator, the largest resources, the places of the frame's targets, and the textures loaded for drawing that no pass drew (section 13) |

Changing `r__aa`, `r__fsr`, `r__dlss`, `r__dlss_model`, `r__xess`, `r__framegen` or `r__hdr_output` applies without a restart of
the game, at the next `vid_restart`. `r__upscale_sharpness`, `r__low_latency`, `r__hdr_paper_white`, `r__hdr_peak` and the grass
(`r__detail_density`, `r__detail_height`, `r__detail_radius`) change with the next frame, without a `vid_restart`. The console of
each feature is in its document (`render-features/`).

A `vid_restart` makes the targets again only when a setting they are made from has changed since (the window's in
`PictureSettings.cpp`, the renderer's own in `CRender::SettingsMadeFrom`, which takes those of the shaders' options from the
table the options are made of), whoever asks for it and whenever; otherwise it does nothing. The log's `*** RESET` line says what
a reset was for and which settings had changed. No reset raises the loading screen. It keeps what the change does not touch:

- buffers, textures, models, the grass, the water map, the adapted exposure;
- the passes with their pipelines, but for the shaders whose sources name a macro of a changed setting
  (`CRender::forget_changed_shaders`);
- the upscaler, while its kind, quality, model and display size are the same;
- the swap chain, while its size and format are the same. A new one is made with the old one handed to the driver
  (`oldSwapchain`), from the layer's own chain to FSR's frame generation and back too (`ChainHandover`).

### 6.2 `r__caps` keys

Key order: `dlss;dlssg;dlssg_max;dlssg_next;fsr;fsrfg;xess;hags;lowlat;rt;rt_tier;vrs_tier;vrs_tile;vrs;sm;wave;fp16;acq;dxc;hdr`.

| Key | Meaning |
| --- | --- |
| `dlss`, `dlssg`, `dlssg_max`, `dlssg_next` | DLSS Super Resolution / DLAA; DLSS frame generation; the frames it can generate per rendered one (1 = 2x, 5 = 6x); frame generation that starts with the next start of the game (section 7.1) |
| `fsr`, `fsrfg`, `xess` | the FFX loader has an upscaling provider; FSR frame generation is registered and has a provider; XeSS runs on this adapter |
| `hags` | hardware-accelerated GPU scheduling is on |
| `lowlat` | the low latency mode: 2 with boost (Reflex), 1 on and off (section 9) |
| `rt`, `rt_tier` | ray tracing is usable this session; 11 with ray queries, else 0 (`render-features/raytracing.md`) |
| `vrs_tier`, `vrs_tile`, `vrs` | 2 with attachment shading rates, else 0; the rate image's texel size; variable rate shading runs (`render-features/vrs.md`) |
| `sm` | the shader model as 60..69, the lower of 6.6 and DXC's; 50 without DXC |
| `wave` | the subgroup size when subgroup arithmetic runs and `sm >= 60`, else 0 |
| `fp16` | 16-bit float and integer arithmetic and `sm >= 62` |
| `acq` | a compute-only queue family is used |
| `dxc` | the engine shaders are compiled by DXC this session |
| `hdr` | the display the window is on is in its HDR mode now |

`-vk_no_rt`, `-vk_no_vrs` and `-vk_no_async` make the device without ray queries, shading rates or the compute
queue, so `rt_tier`/`rt`, `vrs_tier`/`vrs` and `acq` read 0 (section 6.4).

### 6.3 `r__gpu_log`

`r__gpu_log N` prints every N frames the mean of every frame resolved since the previous line (`Backend/GpuTimers.cpp`):
`* [gpu] frame= scene= sun= lights= clouds= march= combine= ms (ao= forward= bloom= aa= post=)`, then the slot fields
(`ripple vrs grass grass_gen snow_prep snow_grid snow_layer shrubs_bend trees terrain trees_bb trees_bake
rt_scene rt_sun rt_ao rt_refl rt_gloss rt_gi rt_lamps effect_vol ssr visor light_smap light_vol retro_sheets post_shafts
post_upscale post_mblur post_final post_pp`), the registered fields (`trees_cpu`, `veg_wait`, `terrain_cpu`,
`grass_cpu`), `frames=` and `named=` (the share of the frame some slot covers). The anatomy follows in
`[gpu.scene]`, `[gpu.sun]`, `[gpu.combine]`, `[gpu.rt]` and `[gpu.rest]` lines (every slot inside its parent, the time
no child covers), then the geometry counts of the G-buffer, the sun and the local lights. `frame` is `CRender::Render`
from the CPU/GPU sync point on, its first timestamp riding with the frame's own work. A slot costs two timestamps;
with `r__gpu_log` 0 only `frame` and the passes ahead of the anatomy are timed. The frame's pace prints on the same cadence
(`* [pace]`, section 9).
`tools/qa/stand/Invoke-StandPerf.ps1` parses every `key=<number>`.

### 6.4 Launch switches

| Switch | Effect |
| --- | --- |
| `-vkdebug` | validation layer (Vulkan SDK), debug names, ffx-api debug checking |
| `-vksync` | synchronization validation as well |
| `-vkstats` | the layer's work counters per frame and per engine scope (`GPU_MARK`, `CGpuTimerScope`), target creation flags, and the GPU's working time against its idle time between submissions (timestamps at the start and the end of every submission) |
| `-vklabels` | debug labels for capture tools |
| `-vk_no_async`, `-vk_no_transfer`, `-vk_no_eds3`, `-vk_no_vertex_input`, `-vk_no_rebar`, `-vk_no_vrs`, `-vk_no_rt`, `-vk_no_gpl`, `-vk_no_multidraw`, `-vk_no_d24`, `-vk_no_rthread` | switch a capability off to test its fallback |
| `-vk_no_marks` | the card marks no passes: the account of a hang does not name the pass it stands in, and the marks' price can be measured (`vulkan-native/ARCHITECTURE.md`, 5.5) |
| `-vk_no_shared_memory` | every texture of the frame has memory of its own: a fault of the picture that goes with it is one of the memory shared by turns (section 2) |
| `-dxc_plain`, `-dxc_debug` | engine shaders without the wave and 16-bit paths; with debug information (section 3) |
| `-no_streamline` | Streamline is not started: no DLSS, DLSS frame generation or Reflex |
| `-vsync_strict` | every vsync'd present waits for the previous one (for pacing comparisons) |

## 7. Frame generation

The manager (`da_framegen.cpp`) hands a backend the depth, the motion vectors and the hudless frame (the 3D frame
before the interface is drawn on it), from which the interface is told apart: it is shown as drawn, never
generated. Frames are generated wherever a 3D scene is drawn, whatever interface lies over it - a menu, the
console, the PDA: the hudless frame keeps the interface out of them. A menu without a scene and the loading screens
generate nothing. With an HDR output (`OUTPUT_TRANSFORM.md`, section 4) the hudless frame is in the back buffer's codes;
AMD FSR takes HDR10 and scRGB, NVIDIA DLSS HDR10 alone. A saved value the adapter cannot run is switched off at the start with one log line, and a
backend that fails holds off until `r__framegen` changes. `vid_fps_limit` keeps counting shown frames: the renderer
sets `Device.dwFramesPerRender` (generated + 1 while generating) and the CPU limiter paces rendered frames at
`limit / dwFramesPerRender`; where the renderer owns the limit (`IRender::OwnFrameLimit`) the CPU limiter stands
aside. Both backends generate **beside the next frame**, so the hudless frame is kept twice, by turns, in a target
both queues own. Rates on the reference machine (RTX 3070 Laptop, the player's settings, DLSS Quality, no frame
limit, the card fully loaded):

| Mode | Rendered frame | Rendered per second | Shown per second |
| --- | --- | --- | --- |
| Off | 15.8 ms | 63 | 63 |
| AMD FSR, 2x | 18.7 ms (19.4 on the graphics queue) | 54 | 107 |
| NVIDIA DLSS, 2x | 20.2 ms (21.8 with the presenting queue held) | 49 | 99 |
| NVIDIA DLSS, 4x | 24.9 ms | 40 | 161 |
| NVIDIA DLSS, 6x | 31.1 ms | 32 | 193 |

A generated frame costs the card time that a fully loaded card takes from the rendered ones; under a frame limit
that leaves it room, the rendered rate stays.

### 7.1 NVIDIA DLSS frame generation

`r__framegen st_fg_dlss` (2x) to `st_fg_dlss_x6`, `da_framegen_dlss_vk.cpp`, through Streamline's `sl.dlss_g`:
- **The plugin is in the process's swap chains only while it is used.** `slSetFeatureLoaded` loads it before the
  chain is made and unloads it with the last one; at the start it is loaded once to learn how many frames it can
  generate (`numFramesToGenerateMax`) and put away. A GeForce RTX 20 or 30 it is not unlocked for never loads it.
- **The swap chain** is Streamline's, through `SwapChainProvider`. The present is made under the layer's queue lock
  (`PresentsUnderQueueLock`): the plugin submits to the presenting queue inside it. It takes queues of its own from
  the device, native optical flow among them (`VK_NV_optical_flow`). The semaphores a present waits for are
  destroyed after the chain, when the whole device is idle.
- **Beside the next frame**: `eBlockNoClientQueues`, with every input tagged `eOnlyValidNow`, so the plugin keeps
  copies and the next frame may write the targets.
- **The interface** is generated apart from the scene and laid over it again (`enableUserInterfaceRecomposition`). By the
  hudless frame alone the plugin takes what is small or pale for a part of the scene: the dot of the sight went along with a
  turning view and was seen twice. It is told how much of each pixel the interface covers (`kBufferTypeUIAlpha`,
  `IFrameGen::WantsInterface`). That cannot be found by comparing the two frames: a dark panel over a dark tree looks like a
  thin one, and the tree shows through it in the generated frames. It is gathered while the interface is drawn: the alpha of
  the back buffer is made nought after the hudless copy, `CUIRender::Flush` draws with the alpha blended as a coverage
  (`CStateManager::OverrideCoverage`), and `da_framegen_interface` hands the result over, in R16F: Streamline 2.14 knows no
  R8 image on Vulkan and reads such a mask as nought, with "format 0 native 9" in the log as the only sign. Checked by
  `tools/qa/water/framegen_hud.lua`.
- **Vertical sync** has no support in the plugin on Vulkan: the chain is made in the mailbox mode, its only one, and
  while vsync is on the engine's own limiter holds the shown rate at the display's refresh rate
  (`IRender::VsyncFrameLimit`, `device.cpp`: the limit divided by the frames shown for each rendered one). Measured at
  165 Hz on 2026-12-20: 26.5 frames rendered a second at 6x, 159 shown.
- **One swap chain in the device.** With two alive at once NVIDIA's driver (621.47) drops what it keeps for
  `VK_NV_low_latency2`, which Reflex and the plugin run on: Reflex does nothing from then on, and
  `vkDestroyDevice` reads the dropped object and crashes the game at its exit. The loading screen therefore has no
  chain (`vulkan-native/ARCHITECTURE.md`, section 9), and at the exit the plugin's chain goes without another one
  in its place (`gvk::EndSwapChain`).
- **Focus.** The plugin generates nothing while the game's window is not the foreground window. A hidden desktop has
  none: a stand there shows rendered frames alone.
- **GeForce RTX 20 and 30.** NVIDIA's runtime refuses them. Universal MFG Unlocker
  (`Externals/mfg-unlocker`, `MFGUnlocker.dll`) changes that in the game's own process: it is loaded before
  `slInit`, on these cards alone (`ADAPTER_FLAG_RTX_20_30` of the adapter's description: an RTX whose driver says, by
  `VK_NV_ray_tracing_invocation_reorder`, that it reorders no rays, which every RTX from the 40 on does), and only when a
  DLSS multiplier is chosen, because it
  adds about 7 s to the start. Until then `r__caps` says `dlssg_next=1`: the options offer the multipliers and ask for
  a restart. The unlocker's own window and log are turned off in `MFG-Unlocker\RTX40MFG-UI.ini` beside the
  executable, which the engine writes; where it cannot be written the module is not offered. The engine counts
  there, in `[Grizzly]`, the starts in which the unlock did not work: refused by the runtime, or twice without an
  answer, it is not offered or tried again before the driver or the game changes. Cards that run frame generation
  natively never load it. Without the file the game offers what NVIDIA's runtime does.

### 7.2 AMD FSR frame generation

AMD FSR frame generation (`r__framegen st_fg_fsr`, `da_framegen_fsr_vk.cpp`, `amd_fidelityfx_framegeneration_vk.dll`, on Linux built
into the program from the same SDK's sources):
- **The queue.** The generation runs on the compute queue (`allowAsyncWorkloads`).
- **The swap chain.** FFX's frame interpolation swap chain takes the place of the layer's VkSwapchainKHR through
  `gvk::SwapChainProvider`: the layer keeps the surface, the back buffer and its copy into the acquired image;
  FFX creates the chain, lists its images, acquires and presents, a generated frame between every two rendered
  ones, from its presenter thread on two queues the device keeps for it
  (`DeviceCreateInfo::presentQueues`). FFX submits to the layer's graphics and compute queues under the layer's
  locks (`gvk::SubmitToQueue`). The UI composition runs on the present queue, on the game's where the present queue is of
  the compute family.
- **One context, several chains.** A resize or a vsync change destroys the chain and makes the next one under
  the same swap chain context (FFX holds one chain at a time); only the chain that ends frame generation, or one of
  other colours, takes the context with it.
- **Streamline.** The runtime makes and presents its real chain through its own imports of `vulkan-1.dll`; where
  Streamline runs they are pointed at its interposer (`da_ffx_vk_route_swapchain`), so its per-frame bookkeeping
  sees every present and DLSS upscaling runs under the generation.
- **Per frame:** configure, then prepare on the immediate command buffer (depth, motion vectors, the camera); the
  generation dispatch runs inside the present, through the swap chain's callback. The UI is told apart from the
  scene by the hudless copy (PrepareV2 of the AMD FSR SDK 2.4, with the reset flag and the camera).
- Measured (RTX 3070 Laptop, DLSS Balanced, vsync): 1213 presents for the first 600 generating frames; 52-53
  rendered frames per second with the generation against 61.6 without it, so about 105 on the screen.
- **The presenter's pacing.** By default it waits out its pacing on the performance counter, a core spinning
  (62-72 % of a core with FidelityFX SDK 1.1.4). The AMD FSR SDK 2.4 runtime takes the hybrid wait and the fence
  waits (`FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING`).

## 8. Ray tracing

The RTX section (`render-features/raytracing.md`): sun shadows, ambient occlusion, global illumination, the lamps'
shadows, reflections on water and puddles and of glossy surfaces (raytracing.md 3.9, after DOOM Eternal), moving
objects and characters (the frame's skinned vertices, section 17), traced by inline ray queries in compute passes (`VK_KHR_ray_query`,
`VK_KHR_acceleration_structure`).
- **Scene and passes.** `da_rt_scene.cpp` and `da_rt_passes.cpp` work through the lane's objects (`da_rt_native.cpp`,
  `da_rt_device.h`): native buffers, acceleration structures, builds with their compacted sizes, compacting copies,
  bindless slots, upload memory by address, all made by the core (`vk_raytracing.cpp`).
- **Binding model.** The passes are compute dispatches of the renderer's ordinary path, so the layer orders their
  inputs and outputs like any other dispatch: inputs t0-t15, the scene at t16 (a view over the top level's storage),
  outputs u0-u7, constants b0, the static samplers as sampler states s0-s3. Beside them: the device's bindless set
  (descriptor indexing with updates after bind, 2D textures and raw buffers in one index space), which the shaders
  declare at `[[vk::binding(n, 7)]]` and the layer moves to set 1 of the compute layout; the geometry and instance
  tables, read by device address from a push-constant block (`GRIZZLY_SPIRV` in `rt/rt_common.hlsli`,
  `vk::RawBufferLoad`).
- **Synchronization.** What the passes read by address or through the bindless set the layer cannot see:
  builds and compacting copies are ordered by barriers (`gvk::AccelBarrier`), the skinned vertices and the vegetation's
  tables, which the device writes, go to their read state before every pass (`da_rt_require_geometry`), the scene's
  textures go to their read layout when they changed (`gvk::RequireRead`, `TextureWriteGeneration`).
  A section leaves the frame's render targets where they are: a dispatch ends the rendering, and the depth it reads
  goes back to being the depth target at the next draw.
- **Objects.** Every acceleration structure in a buffer of its own (256-byte aligned, as the scratch), compacted
  sizes through a query pool, the empty scene a built top level without instances, frame data (instances,
  per-frame tables) in the context's frame memory by address. Vertex and index buffers carry the
  build-input and storage usages, so the level's own buffers feed the builds and the bindless slots as they are.
- **The passes' own shapes** (raytracing.md 3.3, 3.5, 3.6, 3.9, 3.15, 3.16): the filters' guide (`rt/rt_guide.hlsl`),
  the occlusion traced on one pixel of each 2x2 block on High and Ultra and rebuilt by `rt/rt_ao_temporal.hlsl`, its
  guided filter as a compute pass (`rt/rt_ao_filter.hlsl`), the GI temporal pass's group-memory tile, the glossy rays'
  alpha test by footprint, the GI's lamps in one pass, the top level updated in place. `r__gpu_log`'s `[gpu.rt]` line
  splits each ray tracing slot into its dispatches (`rt_scene_blas`, `rt_scene_tlas`, `rt_sun_trace`, `rt_sun_temporal`, `rt_sun_filter1/2`, `rt_ao_trace`,
  `rt_ao_temporal`, `rt_ao_upsample`, `rt_ao_filter`, `rt_gloss_trace`, `rt_gloss_temporal`, `rt_gi_trace`,
  `rt_gi_temporal`, `rt_gi_cache`, `rt_gi_filter1..3`) and the time none of them covers.
- **Requirements** beside the renderer's own (section 1): ray query with acceleration structures, descriptor
  indexing with updates after bind (partially bound, non-uniform indexing, 4096 slots at least), a scratch alignment
  of at most 256; the bindless set holds up to 65536 of each kind. `-vk_no_rt` switches ray tracing off.
  Validation (`-vkdebug -vksync`) reports nothing of the lane.

## 9. Low latency and async compute

- **The low latency mode** (`r__low_latency`, Video > Screen; 1.7.0, `Deferred/da_low_latency.cpp`) is the player's
  choice, on by default, with frame generation or without: a frame is held before its input is read until
  the card is about to run out of work, so no finished frame waits in a queue. The hold is at the frame's start
  (`IRender::FrameMarker::FrameStart`); the engine then takes in the window's events, so the input is the newest there
  is. The mode is one call of the driver and changes with the next frame: no device, chain or context is made again.
  The engine's limiters - `vid_fps_limit`, the display's rate under the plugin's vertical sync - stay the only ones:
  neither driver is given a limit. The driver holds the frame where it has an interface for it, the engine where it has
  none; no preset touches the choice.
- **Reflex.** Streamline loads `sl.reflex` and `sl.pcl`, and the device asks for what they require
  (`VK_NV_low_latency2`, merged with DLSS's requirements). The layer's swap chain calls go through Streamline's
  interposer (the `deviceProc` of the device), so the Reflex plugin puts the latency mode on every chain
  (`VkSwapchainLatencyCreateInfoNV`) and sleeps the frame on it; the presents carry the frame token's id
  (`gvk::SetNextPresentId`), so the latency markers name the frames they belong to. The simulation's markers
  come from the game thread, the render submission's from the recording thread, where the frame's work is handed over.
  Streamline starts with the renderer on an NVIDIA card for DLSS in any case, and the device and every chain have what
  Reflex needs: the mode costs no further module. DLSS frame generation holds it at On at least (section 7.1). The mode
  is sent when it changes and once to every new chain; the log says `* [Reflex] low latency mode: ...`.
  Without Streamline, on Linux, the layer calls the extension itself: it puts the latency mode on its chains, sleeps on a
  semaphore of its own (`gvk::SetLatencyMode`, `LatencySleep`) and sets the markers of the same places (`MarkLatency`). A
  chain of FSR frame generation is not the layer's and has no latency mode.
- **Anti-Lag.** With `VK_AMD_anti_lag` (the `antiLag` feature) `vkAntiLagUpdateAMD` is called before the frame's input
  is read and before its present, with the same frame index (`gvk::AntiLagUpdate`). Off hands the control back to
  AMD's driver and its own setting. The extension has no boost: On is all the row offers.
- **The engine's own hold** (1.7.1; a GeForce without Reflex, a Radeon without the extension, Intel, any card of another
  maker): after the late start (below) has waited for the card, the card begins with the last frame, and the new one waits on
  for the shortest time the card needed for a frame in the last seconds, less the longest way from an input to the card
  and 2 ms (`LateStart::hold`). It reaches the card just before that is done: the input is younger by up to a whole frame
  more, and no frame is lost. It stands aside under frame generation, which paces its own.
- **The late start**, with the mode or without and on any card (`Deferred/da_frame_pace.cpp`, `LateStart.h`). A frame
  may not draw before the card has finished the frame before the last. While a frame gets from its input to the card in
  2.5 ms less than the card needs for one - the main thread's work and what the recording thread takes longer than it,
  the longest of the last seconds -, the frame waits for that at its start, ahead of the input, and not ahead of the
  drawing: the input is younger by the time of the wait, up to a whole frame of the card, and no frame is lost,
  because the card still has a frame to work on. Under 1.5 ms the wait goes back to the drawing. No wait passes for work
  (1.7.1): the main thread's are left out wherever in the frame they are (`Hitches::waited`), and so is what the last
  frame's present kept the recording thread from this one. Until then generated frames, whose present waits for the
  display, hid some 10 ms of a frame in either, and the wait stayed ahead of the drawing. With `r__gpu_log N`
  the log says `* [pace] cpu= tail= gpu= frame= ms late= hold=`: the main thread's work, the recording thread's rest
  (`gvk::FrameTail`), the card's work, whether the wait is at the start, and the engine's own hold.
  With `-no_streamline` a GeForce goes by the engine's hold as well.
- **Async compute.** Every pass of the engine's own is recorded for the graphics queue at its place in the frame; the
  compute queue (`gvk::Queue::Compute`) is AMD FSR frame generation's alone. The DirectX 12 renderer of 1.5.0 ran GTAO
  and the ripple solver as jobs of a second queue: they did overlap the shadows and the G-buffer, and every variant
  lost frame rate on a laptop card held by its power limit (`vulkan-native/PERF_DESIGN.md`, section 8). There is no
  option row and no console command for it; `r__async_verify` is taken from old configurations and changes nothing.
- **The cloud march's early-out.** `da_clouds_march.ps` runs after the G-buffer and reads its depth
  (`$user$depth_copy`): a half-size texel whose whole footprint, with a border of one pixel, lies in front of the far
  plane is not marched and holds the alpha -1, which the history and the composite leave out (`da_clouds_hist.h`).
  Under an odd render size a texel covers no whole block of pixels and every texel is marched.

## 10. Measured (16.10.2026, RTX 3070 Laptop, 2560x1440 Extreme, DLSS Balanced)

Scene: `qa160 - quicksave7`, July noon, wind frozen, weather pinned to `af3_slight_clear_steady_3`
(`level.set_weather(..., true)` - an unpinned save loads a random weather, and a sunless one takes 4 ms
off the GPU frame), vsync off, 10 s of FPS; noise between runs about 1.5 FPS. GPU-bound (utilisation about 99 %):
58-59 FPS.

Ray tracing (17.10.2026, the same scene with every RTX effect on at High; the laptop ran in another power state that
day, about a fifth slower than above): 44.7 FPS with ray tracing, 46.4 without it; on the marsh (`bolota`, reflections
on the water) 33.5. GPU passes: scene 0.28 ms, sun 0.6, occlusion 0.75, reflections 1.6-2.1.

Where the CPU is the limit (18.10.2026, `light_test`: the Jupiter hall at night, a hundred lamps, frame generation
off, 20 s after the load so the spawning settled): 35.8 FPS before the changes of that day, 38.3 after. The game
thread's rendering pays the layer's own work and the NVIDIA driver's in equal parts; what stays is the driver's share
of about 1000 pipeline binds, 90 renderings and 2100 draws a frame. The environment's sky and env cubes had made 28
shader resource views a frame (`CTexture::surface_set` of the same surface), and the exposure pair's views were made
every frame (they now swap with their surfaces). With frame generation under vsync the stand rendered 31 frames a
second against 37.6 without it (measured before these changes, right after the load).

## 11. Measured for 1.7.0 (08.12.2026, RTX 3070 Laptop, i7-11800H, 1920x1080)

Stand: `Invoke-Stand.ps1`, scenario `render_check` on `qa_pedro` (the walk outdoors), weather pinned, the
climate held at -5 C (`qa_air_temp -5`: snow on the ground), FSR, DLSS, frame generation and vsync off, 150 s.
The laptop's GPU power limit moves between runs (Dynamic Boost: 58 to 100 W, the processor's draw takes from
it), so a pair is run back to back and its clocks are logged (`nvidia-smi`); runs differ by about 2 %.

| | FPS |
| --- | ---: |
| before 1.7.0 | 79.9-84.1 |
| 1.7.0 | 102.0 |
| 1.7.0, final run | 95.8 (GPU limit 86 W) |

The frame is GPU-bound: with `-vkstats` the GPU idles 0.03 ms a frame between submissions, so the recording thread
feeds it in time. The gap before 1.7.0 was the steep parallax of the G-buffer (`sload.h`): up to 46 height reads a
pixel through the anisotropic sampler cost about 2.8 ms, because the Vulkan driver filters exactly as asked (the
G-buffer's GPU time with parallax off: 1.04 ms). The reads now take one explicit level a pixel - the level the
samplers' anisotropic filtering (`r__tf_aniso`) would choose, two levels blended only in the middle 40 % between them -
and the search and the self-shadow march end as soon as later steps can change nothing: the G-buffer went from 3.84 to
1.4 ms, with no visible difference in the stand's pictures. Not a cause, measured: the barrier batch at the start of
every deferred command list (skipping it changed nothing), the CPU's waits (no spinning core is left).

## 12. Materials (1.7.0)

The Vulkan renderer shades by roughness and metalness (`da_pbr.h`), with no target and no texture read the
stock picture did not have: what a material is fits the G-buffer as it was.

- **Roughness is the gloss.** The light model has been DOOM Eternal's GGX since 1.6 (`lmodel.h`): smoothness
  s = saturate(gloss · `r__spec_smooth`), perceptual roughness 1 - 0.8 s, so 0.2 is the smoothest a surface gets.
  A material set writes its roughness r as the gloss that gives it back (`da_pbr_gloss`), and everything that
  reads the gloss - the lights, the sky's reflection, the screen-space and the traced reflections, rain and
  wetness - reads the set's roughness.
- **A set and its metal live in bits no other writer combines so.** The optimised G-buffer's position target packs
  the hemisphere, the material code and flags into the bits of its fourth channel (`gbuffer_pack.h`). Bit 25
  (`USABLE_BIT_13`) is the code's fifth bit, which bit 31 carries as well, and bit 26 (`_14`) the guard that keeps the
  FP16 exponent off its all-ones value: every other writer stores bit 25 as bit 31 and the guard exactly when bit 25
  is clear. A set writes code 3, no guard and its metal in bit 25, so its word is the one with bits 26 and 31 clear -
  told from every other material whatever its code (`lod.ps` and the sky store code 0 as well) - and never an
  infinity. A set's fractional
  metalness (a blend) is dithered into the bit by interleaved gradient noise over the frames and resolved by the
  temporal antialiasing; without a temporal filter the bit is cut at one half.
- **A material set reflects by the metallic workflow.** Its dielectric reflects at f0 0.04, its metal at its linear
  base colour and with no diffuse - the workflow of the engines that use it (Unreal's `ComputeF0`: lerp(dielectric,
  base colour, metalness)). Its diffuse is slice 0's of the light model's table: code 3 is that slice's middle
  (code 0, which `lod.ps` and the sky store, reads the table where it wraps, Metal and OrenNayar half and half).
  Under thin snow (a cover between a tenth and a half) a set's metal goes over to the dielectric pixel by pixel.
- **The stock content converts by itself and keeps its picture.** A stock texture's material value (its `.thm`)
  picks a pair of slices of the light model's table (OrenNayar, Blinn, Phong, Metal); the share of the Metal slice
  in that pair, times `r__pbr_metal` (0.5), gives the pixel's reflection the hue of its base colour at the
  luminance the stock reflection had. Its diffuse stays: the stock textures were painted for the stock light
  model, and taking it away would darken every metal of the game. Foliage and snow are not touched.
- **The hue reaches every reflection.** The light passes accumulate the specular as one number, computed with f0's
  luminance; `combine_1.ps` turns it into the colour of Schlick's Fresnel per channel over Schlick's at f0's
  luminance, taken where the lobe peaks (H on N, so l.h is n.v): the hue of f0 face-on, a white grazing reflection,
  the luminance the light passes gave. The sky's reflection, and with it the
  screen-space and traced reflections, take the environment BRDF per channel of f0 (A (1 - f0) + B f0, the form
  Unreal's `EnvBRDF` has as F0 A + F90 B).
- **A model wears a set through `models\pbr`** (`models_pbr.s`, `deffer_pbr.ps`; `models\pbr_aref` tests the
  coverage): the base colour is the surface's texture, its normal and surface maps are the same name with `_n`
  and `_rma` (TEXTURE_MAPS.md). The set's ambient occlusion darkens what the sky lights.
- **What lights nothing is not filtered.** The sun's accumulation (`accum_sun_near.ps`, `accum_sun_far.ps` and the
  `accum_sun_all_*.ps` built on them) asks before the shadow filter whether the light is zero - the cloud's mask, the
  traced sun shadow, the
  cascade seam's share (`da_sun_share`), a surface turned from the sun that is neither foliage nor snow - and returns
  0 there; the lamps' volumes do the same (LIGHT_VOLUMES.md). `DA_PBR_PIXEL` runs after those tests.
- **The sky's reflection is read where it is weighed in.** `combine_1.ps` sets `da_env_lazy` before `hmodel_parts`
  (`hmodel.h`), which then leaves the specular cube unread and keeps its direction and level; `da_env_s` reads it
  exactly as it would have been read, only where its weight (`1 - mirror.a` times the environment BRDF's) is not zero.
- **The steep parallax's self-shadow** (`sload.h`) reads the height under the found point and marches toward the sun
  only where the sun is above the surface's tangent plane (or the height's debug view is on); below it the
  self-shadow is 1.
- QA: `r__spec_ggx 4` draws a set's metalness (red) and its pixels (green), and the hue share of the stock
  metals (red); `tools/qa/water/pbr_check.lua` shoots an AK-74 in the hands lit, in that view and with the stock
  metals' hue off.

## 13. Video memory (1.7.0)

The Ultra preset with every traced effect fits an 8 GB card at 2560x1440 on the largest levels: the budget Vulkan grants
the process there (`VK_EXT_memory_budget`) is some 7.25 GB, the rest is the desktop's and the other programs'.

- **The census** (`r__vram_census`, `gvk::LogMemoryCensus`; also written by itself when the traced scene is refused for
  memory): the budget and the process's use, the allocator's blocks against what is placed in them, every resource
  by kind and by the code that made it (the creator's address, which the program's symbols turn into a line), the
  largest ones by their debug names, and the textures: those loaded for drawing, those no pass bound for the last ten
  seconds and, by folder, those no pass bound since they were loaded (`CResourceManager::LogTextureUse`, the frame
  `CTexture::Apply` and the traced scene stamp). `tools/qa/water/vram_census.lua` writes it on the stand.
- **What it costs** (Cordon, Ultra, every traced effect, 2560x1440, before this section's changes): 5.7 GB of
  resources - 2.7 GB of textures, 1.8 GB of render targets, 1.2 GB of buffers, of which that build's generated trees and the
  shrubs were 0.7 GB (elements, axes, bends, the cut's lists) and their texture arrays some 0.3 GB.
- **Texture streaming** (`Render/da_texture_stream.cpp`, `.h`): a world texture loads its tail - the mips whose larger
  side is at most 128 texels, a few kilobytes - and a pass that binds it asks for the chain its nearest draw needs. As
  the scene is gathered, every object drawn tells its textures its size on the screen (its bounding sphere over its
  distance) and they want the mip that gives it the preset's texels a pixel (`texels_per_pixel` of `configs\engine\texture_streaming.ltx`: four from Default on, the room an
  atlas or a stretched mapping needs, three on Low, two on Minimum);
  while the camera moves the distance is the least on the way it goes until a level asked for now has come
  (`CameraApproach`: one speed and one mean time of a load for all), so what a driver comes to is sharp when he is there -
  not while the memory is short, not after a jump of the camera, and nothing for whoever stands;
  a pass with no gathered object behind it (a particle, a decal, a pass of its own) wants the whole chain. The loaders
  (ASSETS.md) load the chains asked for from the same files (any format the loader reads), the ones with the most missing
  texels on the screen first, and the main thread swaps them in between frames, a few frames' worth at a time; until then the texture draws with the mips it has - a blur for a
  moment, never a stall. A part of a chain that does not load is asked for whole once; a whole chain that does not
  load leaves the texture with the mips it has. A level no draw
  needed for 20 seconds steps one level down, a chain no pass bound for two minutes gives way to the tail at once
  (the tail stays beside every chain); while the video memory is within 1 GB of its budget those waits are 5 and 15
  seconds, the longest idle first, until 1.5 GB is free, and what gives memory back goes before every chain that would take
  more of it. The precache's frames ask for what the first view needs and
  the loading screen waits for it. A texture of the traced scene's tables keeps at least its 512-texel mip
  (`CTexture::stream_floor`): a texture only the rays see asks for that much. A stock tree a SpeedTree model replaces keeps
  its tail; the trees' bake reads its whole chain for that frame alone (`CTexture::Ready`) and the stream takes it
  back. Not streamed: the interface, fonts, the sky, the lightmaps, the terrain, the details, cube maps and volumes,
  and the engine's own textures; a consumer that keeps a texture's view or surface itself (a projector, a colour
  grading map, a ray traced pass's own texture) pins its whole chain (`CTexture::Pin`).
- **The first file** (`CTexture::LoadAhead`). Until it comes a texture has nothing: no size, no view.
  - Behind the loading screen every file goes over the loaders: the level's textures as two batches
    (`da_texture_stream_batch`), what a model or a window names later one by one, and the next frame of the screen begins when
    all of it has come (`da_texture_stream_join`).
  - In play the textures of a model that is loaded, or of a piece of the level that streams in, are asked for with it
    (`TexturesAhead`). It is drawn from the first frame all of them are there, never with some of them missing
    (`da_texture_stream_there`, as the scene is gathered); a model that is seen meanwhile raises its files before all others, by
    its size on the screen, and has them come with the level it needs. The same gathering asks for a texture that nobody has
    asked for since its level ended.
  - What somebody will need in a while - the next sky and its clouds, half a minute before their hour (`env::Sky`) - is
    announced; until it is there its owner draws something else.
  - A pass that binds a texture whose file has not come loads it there and then (`CTexture::apply_load`): the hands, the
    interface, an effect of a script's. The account of slow frames names such a file.
- **A file without mips** has no tail: it loads as a placeholder - one texel, one block of a block format, of its
  colour averaged over a sample of the file, its alpha 0, so a sprite or a cut-out draws nothing - and the first frame
  a pass binds it the loaders bring the whole file, which goes back to the placeholder after two minutes unbound
  (`DaTextureTail::placeholder`, `CTexture::m_noLevels`). A format whose channels the loader does not average (BC6H,
  BC7, the 16-bit and float ones) loads whole.
- **The streamed chains' blocks** (`gvk::StreamedAllocations`): the chains the stream swaps in and out live in 16 MB
  blocks of their own, so the holes they leave do not pin the blocks of the textures that stay. Once the holes add up
  to 48 MB the emptiest such block, at most half full, is emptied: its chains are loaded again into the other blocks'
  holes - never into a new block or system memory, and only when a fit of every one of them was found first - and the
  empty block goes back to the driver (`StreamedEvacuation`). The census lists the blocks by kind.
- **A season's change** (`CResourceManager::SyncTextureSeason`, `da_texture_stream_file`): a picture texture whose
  file the season moves comes over the loaders - its new tail and the level that was bound - and takes the
  old file's place between frames; the old season is drawn until then, the old file goes with the swap, and the
  temporal history starts over. The stream loads nothing else for it meanwhile; a consumer that needs its whole chain
  at once loads the new file then, and one that can wait asks for it (`CTexture::Prepare`: the stock path's far tree
  copy made again for the season, TREES.md). A video, a GIF or a sequence reloads at once, as before.
- **The snow's level fields, shells and ground window** (SNOW.md) are made by a thread of their own when the season brings
  snow and given back a minute after it melts: before the onset the level holds none of their some 120 MB.
- **The targets of a part of the frame share their memory** (`Render/FrameTargets.cpp`, `Render/FrameMemory.cpp`). A
  table names them with their format and size, the passes of the frame in their order, and which pass makes or needs
  which target. The life of a target follows from the table: from a pass that makes its contents to the last one that
  needs them. The renderer lays targets whose lives never meet over one another in heaps of 256 MB at most
  (`plan_frame_memory`) and makes each in its place (`ref_rt::create(memory, target)`); which of them holds the bytes
  follows from their use (section 2, "Memory shared by turns"), and so do the barriers.
  - The frame says which pass it is in (`enter_frame_pass`): `CRender::Render` to the lamps, from there
    `CRenderTarget::phase_combine`, whose steps are a table in the order of the passes, one for each, held to it when it
    compiles.
  - A new target of a frame is a line of the table and its uses; a pass that comes to use a target earlier or later than
    the table says is a change of its uses. The log names once a target used in a pass outside its life (`is used in the
    pass 'Bloom', which its place in memory was not planned for`), whether or not its bytes were taken by then; of one
    that lost them the shader gets zeros (`is read after another target took the memory they share`).
  - The scene has two targets: a pass that draws it anew draws into the second, and the two exchange their images
    (`CRenderTarget::exchange_scene`). The next frame puts them back before it draws the scene (`restore_scene`), so the
    second one's memory is free until the antialiasing.
  - What the next frame reads is not in the table and keeps memory of its own: the histories, the exposure, the motion
    vectors, the G-buffer's position, the depth, the shadow maps, the traced light's world cache, the targets of the swap
    chain and of the interface.
  - A pass the options switch on and off counts as one that runs; an upscaler, an HDR output and the traced effects are what
    the renderer is made with.
  - The plan of all targets in the table, against a memory of its own for each: 104 MB against 333 at 1707x960 upscaled
    to 2560x1440 with every traced effect, 222 against 649 at 2560x1440 with them, 95 against 227 at 1920x1080 without.
    The log states the renderer's own at its start (`* [targets]`), `r__vram_census` every target with its place and its passes.
- **What does not need its memory gives it back or never takes it**:
  - the native TAA's history is there while it runs (`CRenderTarget::taa_follow`): 25 MB at 1707x960, 56 at 2560x1440, that
    a frame with an upscaler or without TAA does not hold;
  - the traced lamps' visibility is two bits a lamp in one texel (raytracing.md 3.12): 30 MB at 2560x1440 instead of 120;
  - the screen-space reflections' scene and history go after 60 frames in which the traced reflections answered, and come
    back the frame they are wanted (some 90 MB at 1440p);
  - the textures of the effects' volumes, one set for all of them, are made the first frame that draws one and grow with
    what is asked of them; what the volumes cast (`EFFECTS.md`: a map of 2 MB and 2 MB over the view at 2560x1440) is there
    while one casts and goes 600 frames after;
  - the shrubs' GPU cut takes the room its lists need (SHRUBS.md), not the 64 MB of the most a frame may ask;
  - the blade grass's ground window is 16 bits a texel (GRASS.md: 32 MB instead of 64 at the Maximum distance);
  - the traced scene's reserve is 256 MB, and a scene refused for memory is built once the memory is free
    (`render-features/raytracing.md`).
- **Patterns that turn every frame** (`da_dither_frame`, `Render/da_temporal.h`): the dithers of the blades' heads, of
  cut and fading leaves, of the trees' far cards, of a set's metal bit, of the wallmarks and of a fading LOD turn their
  pattern each frame only while TAA or an upscaler sums the frames into a partial coverage. Without one (FXAA, SMAA, no
  filter) there is no pattern at all: a still one lay over leaves, marks, snow and the gun as a grid of dots, so each of
  these shaders asks `da_dither_cut` (`da_dither.h`) for its threshold and gets the noise under a temporal filter, one
  half otherwise - a hard edge at half the coverage. The contact shadows march without noise, and the sun's cascades cross
  over by weight (`da_sun_seam.h`). The motion vectors alone are no sign of a
  temporal filter: the traced effects turn them on under FXAA, and the blades' heads, the shrubs' and the trees' leaves
  then flickered pixel by pixel on every frame - the "grass blades appear and disappear" seen while walking.

## 14. Texture loading numbers (`[texload]`)

`Render/da_texload.cpp` times every texture load (wall time; read = archive open and LZO inflate; create = the
resource's creation; codec; bytes), whatever path took it, and keeps three groups apart:
- **A level's batches** (`da_texture_stream_batch`): one line per batch, written when it is joined
  - `* [texload] batch <label>: N textures queued, M loads, MB, wall ms, wait ms, create ms, read ms, codec ms cpu`; `* [texload] final upload call <ms>` when the level's final upload returns.
- **A level's synchronous loads** outside the batches, split into its load (until the level is ready and its precache
  frames are over) and its play: count, MB, total, max and p95. What the stream loads (section 13) is no game load
  and is not counted.
- **Geometry**: `* [texload] geometry <file>: <ms> (cpu)` for `CRender::LoadBuffers`.

`r__texload_stats` prints the last batches, both synchronous groups and `live textures` (every `CTexture` alive: the
leak check of a level change); a level unload, or the next level load, prints the groups once.
`tools/qa/water/texture_load.lua` takes the numbers on the stand (the stats, twelve stock items spawned next to the
player, 20 s, the stats again).

## 15. Item pictures (1.7.0)

`Render/da_item_pictures.cpp` draws the models of the inventory's items into pictures for the interface
(`IUIRender::DrawModelPicture`; what is shown and when is the game's, `src/xrInterface/Views/Items/UIItemPicture.cpp` and `INTERFACE.md`).

- **One picture per look and size.** The key is the model, its visible bones, the pose and the width and height in pixels
  of the screen; the quad is drawn one texel to a pixel. A picture nobody shows for ten minutes goes, and past 48 MB the
  one unused longest, never one of the last frames. Every picture goes before a device reset and is made again when asked.
- **When.** At the end of `CRenderBase::Begin`, on the immediate context, before anything of the frame: up to three models
  begun and three pictures finished a frame. A model waits for the mips of its textures it needs (`CTexture::Prepare(top)`),
  so no file is read on the way; the interface shows the item's icon until then.
- **How.** The model's own deferred elements write a small G-buffer of 3 x 3 samples a pixel (kept ten seconds after the
  last picture), through an orthographic camera fitted to the vertices of the visible bones. `da_item_picture.ps` lights the
  samples - a key light from the upper left, a weak cold rim, an even sky and floor, occlusion from the depth buffer, the
  gloss and the metal bit of the G-buffer - and resolves them with straight alpha; `da_item_picture.vs` finds the exposure
  of the whole picture. Nothing of the level takes part.
- **Refused** for good are models with a surface outside the G-buffer (sorted or distorting) and animated skeletons without
  an `idle` cycle.

## 16. The interface's draw list (1.7.0)

`Render/UIRender.cpp` over `Render/ui_draw_list.h`: what a window draws is recorded, and drawn when the interface hands
the frame back.

- **A run is one draw call.** Quads, lines and shapes of one shader (a shader, its texture and its states), one plane and
  one scissor make a run. A thing joins an earlier run of its key when nothing recorded between them covers a pixel of it,
  so the picture is the one of the order the windows drew in (`ui` of GrizzlyTests paints both and compares). A scissor
  that cuts nothing off a thing is no part of its key. What may lie under a thing is looked for in the tiles it touches.
- **What is never moved.** A shader whose vertex shader may put a corner elsewhere (`keeps_corners` knows those of the
  interface that do not) and everything drawn in the world (`pttLIT`) count as covering the whole target. A shader that asks
  for `xms_ui_rect` or `xms_ui_uv` draws every window alone, with the rectangle the window had.
- **When.** `UIRenderImpl.Flush()` stands where the renderer takes the frame over: around the menu's passes, the PDA's
  screen, a hand-held device's screen, the frame's combination, the pictures of a shader layer, a clear, a screenshot, the
  debug lines, the graphs, ImGui, the end of the frame. A pass that draws into the interface's target or changes it calls
  it first.
- **Shapes** (`xms_ui_shape`) carry their size, corner, border and mode in the vertices, so shapes of any style share a call.
- **Texts are laid out once** (`xrEngine/GameFont.h`). `CTextRun` holds the glyphs of a text with their places; a line of a
  window keeps its run until the text, the font or its interval changes, and drawing it makes quads of the list and reads no
  text. A text that names the key of an action (`$$ACTION_<name>$$`) is laid out for every drawing: the key follows the
  bindings and the device in the player's hands. What `OutNext` and its like say is laid out as it is said and drawn by
  `OnRender` in one call of the list. A text is read by `TextSigns` alone, in the code page or in UTF-8.
- **Letters from outlines** (`xms_ui_text`, FONTS.md) are quads like those of a bitmap font: their pictures lie on pages
  the engine fills through `IUIRender::UpdatePage`, the pages are layers of one texture, and all texts share a run.
- **Windows know where they lie.** `CUIWindow::GetAbsoluteRect` answers from the window until any window moves, changes its
  size or its parent.

## 17. Skinning

A model's vertices are skinned once a frame, by one compute pass, for everything that reads them: the G-buffer, the
shadow maps, the forward passes, the motion vectors and the rays (`Render/Skinning.cpp`, `r3/da_skinning.hlsl`).

- **One vertex format.** Whatever the number of links in the model's file (one to four), a part's vertex is a
  `SkinVertex` of 48 bytes (`Render/SkinVertex.h`): the bind pose's position, the normal, tangent and binormal in ten
  bits an axis, the texture coordinates, four 16-bit bones, four 16-bit weights that are exactly one in sum. A bone is a
  whole index, so a skeleton's size is bounded by `u16` alone. The processor keeps the same vertices for bullets, marks
  and the bones' boxes.
- **A part that rides one bone** is not skinned: its vertices are drawn as they are with the bone's matrix in the world,
  and the rays instance its structure with it.
- **The pose.** `CKinematics::skin_pose()` holds the bones of this frame and of the previous one, copied when the
  first view of the frame asks for the skeleton. They are the pose the frame publishes (`ENGINE_ARCHITECTURE.md`,
  section 3), which stands still until the picture is done; a pose made again invalidates them. A skeleton the last
  frame did not draw, and every one after a history reset, moves from where it stands.
- **The claim.** A view that lists a part (`insert_dynamic`, `insert_static`, the rays' collection) claims its place
  among the frame's vertices (`skinning_place`): any thread, one lock on the first claim of a pose, none after. Every
  view gets the same place. The places are cut from chunks of 128 thousand vertices, made when the frame needs them
  and given back after 120 idle frames.
- **The dispatch.** `skinning_flush()` skins what was claimed since the last one: a palette per pose and frame in upload
  memory, written once however many parts read it (`Render/SkinPalettes.h`), a dispatch per chunk, groups of 64
  vertices. It runs before the ray tracing scene or the first pass of the frame, whichever comes first, and before every
  command list (`CBackend::execute`) and every immediate draw that could need it, so a part claimed late (an item
  picture, a late view) is skinned before it is drawn. The timer is `skinning`.
- **What a draw reads.** Stream 0: the position in the model's space, the packed directions, the texture coordinates (32
  bytes). Stream 1: the position in the previous frame's pose (`POSITION1`) and the bind pose's (`POSITION2`), which
  only the G-buffer shaders take. Vertex shaders see one kind of skeleton vertex, `SKIN_0` (`v_model_skinned_0`,
  `skinning_0`); `SKIN_NONE` is a model without a skeleton. A mod's own shader with branches for `SKIN_1..4` works
  through its `SKIN_0` branch. A mod's `skin.h` that unpacks quantised positions (`ResourceManager::CompatibilityCheck`)
  gets the position and the texture coordinates quantised as it expects.
- **A torn body** (`IKinematics::LL_Tear`, MODDING.md, "Dismemberment"). The bones that are gone are named once; the
  skeleton then draws parts of its own in place of the model's until it goes back to the pool (`SkeletonTear.cpp`). They
  are cut in the bind pose (`Render/SkinCut.h`): a vertex goes with a limb when more of its weight is on the bones that
  are gone, the faces between the two are cut along a ragged line, and what is left forgets the bones that are gone. The
  rim of the hole is closed by a funnel of flesh with a texture of its own (`models\model`, `gore\gore_cut`), one part for
  all the holes; which slice of the texture a cut shows, how it lies on the limb and where the bones stand out of it is
  `Render/SkinSlices.h`. Fingers that one bone moves together are told apart by the mesh (`Render/SkinStrands.h`): beyond
  the knuckle they are separate pieces of it, and for the cut each gets bones of its own. The piece that has come off is the same model with the other set gone, so the two edges are one line.
  Such a skeleton has no card of a distant view and no simplified model.
- **Crowds.** The models of effects (`EFFECTS.md`, "What is drawn") have no skeleton of their own each: `MeshPoses` keeps
  the poses of a motion, sixty a second, each worked out once, and all who stand in one in a frame are instances of the
  same skinned vertices (`Render/MeshPoses.h`, `Render/EffectMeshes.cpp`).
- **Not here.** Linear blending is what the game's models were weighted for; dual quaternions would change their
  shapes. A mark on a body holds on to the bones it was made on (section 20) and needs no vertices.

## 18. What a view sees (1.7.0)

The main view, the sun's cascades, the rain's map and every lamp's face walk the scene the same way
(`R_dsgraph_structure::build_subspace`), each in a context of its own and beside the others.

- **An object tells what it shows once a frame** (`SceneProxy`, `xrEngine/IRenderable.h`). `renderable_Parts` lists the
  visuals with their matrices: a model, the weapon in its hands, its gear. The first view that reaches the object asks
  it, whichever thread that is, the others wait for that and read the same list; so do the rays. An object brings its
  transforms and its effects up to the frame there, and does nothing else: being asked is not being seen.
- **`renderable_Drawn`** is what an object does because a view draws it (it is updated every frame from then on, a
  weapon lights its muzzle flash). It comes once a frame, from the first view that draws the object.
- **A part's flags**: `Ghost` casts a shadow and is not seen, `Unshadowed` is seen and casts none, `Hands` goes through
  the first person's own projection and depth.
- **The first person** is not in the spatial index. `CCustomHUD::Tell_Scene` lists its parts on the main thread before
  any view is walked: the body under the player's eyes, the hands with what they hold, the casters of his shadow in the
  world. The views take them by hand.
- **An object is in every sector its sphere reaches into** (`SpatialData::place`, `R_dsgraph_structure::find_place`,
  `Render/SectorVolume.h`), and a view that reached any of them sees it. Two sectors are the beginning: the one a ray
  finds under the object's point, and the one its way led into through the portals, which a ray through a gap in a floor
  does not change; from them the set grows through every portal the sphere touches. What stands under the open sky is in
  the level's largest sector too. A set of more than seven sectors is all of them. The sectors of what moved are found
  once a frame before the views (`refresh_sectors`), with rays only for what moved a quarter of a metre or passed a
  portal.
- **A lamp's face** starts its walk in the sector under the lamp. A lamp whose light the main view does not show has no
  face to draw: the depth of the frames before tells (`LIGHT_VOLUMES.md`, section 9).
- **The level's own geometry is flat** (`Render/StaticScene.h`, `CRender::Statics`): the leaves of every sector's tree in
  the order of the tree, sixty-four to a group, their spheres and boxes side by side (`Render/LeafGroup.h`). A leaf
  decides alone; no hierarchy above it is asked. A tree with an impostor (`FLOD`) is one leaf with a list of its parts.
- **The draw distance is measured once a frame for all views** (`StaticScene::frame`, from the player's camera): the
  distance a leaf's volume is worth (`r__optimize_static_geom`) and its size on the screen, with a dead
  band of 15 % for one that is drawn. The verdict is a bit per leaf; the main view also shows the leaves on their way in
  or out (`r__fade_time`).
- **A view reads the groups of the sectors it reached** (`R_dsgraph_structure::add_statics`): the group's box against the
  planes of an opening, then four leaves at a time against the planes the group crosses, the verdicts of all openings
  into one mask; what is left meets the occlusion raster in the main view (the group first, then the leaf) and goes into
  the lists. A leaf comes once, however many openings show it.
- **Whoever edits a sector's tree says so** (`StaticScene::outdate`): a piece of the level that comes or goes, the plants
  and the reeds that stand in for the stock ones. A piece names the roots it hangs on, and the next frame takes in
  their sectors alone; the others name none, and it takes in every sector. A leaf that stayed keeps its verdict and its passage. A skeleton or a particle system in a sector's tree is
  not static and is left out with a line in the log.

### 18.1 Occluders

A level's `level.hom` is a rough mesh of its walls and ground (HOM). Every frame a job draws it as the player sees it into a
picture of depth (`Render/OcclusionBuffer.h`, held by `CHOM`), and the main view, the portals, the grass, the reeds and the
plants ask whether a box or an opening is hidden behind it. The occluders are rougher than the walls they stand for, so a
portal's opening is asked for with 1/128 of the screen round it.

- **The picture** is 256x144 floats, whatever the screen, in tiles of 8x8 with the farthest depth of each. It belongs to its
  object. The questions change nothing and take no lock: any number of threads may ask once the frame's job is done.
- **A pixel is filled whole or not at all.** One triangle has all of it, or several have it together: from the one under the
  middle of the pixel the way goes over every edge inside the pixel to the triangle that runs along that edge, and all of
  them have to be there. The edge of an occluder never covers more than it does, a gap narrower than a pixel stays open, and
  a seam inside a wall is no gap. The pixel holds the farthest depth its triangles have in it.
- **A question** takes every pixel its rectangle touches and is refused only when all of them are nearer than the nearest
  point asked about. What lies off the screen counts as its border; what reaches the near plane is seen.
- **Two occluders are one surface** where they share an edge: corners nearer than a centimetre to each other are joined at the
  load. A triangle whose `flags` are zero hides only from its front.
- **The work**: the triangles are set up in doubles, in parallel; those that are drawn are sorted from the nearest on and
  dealt to the rows of tiles; every row is a job, and what a triangle fills alone goes four pixels at a time.
- **A broken file** - one that cannot be opened, has no chunk 1 or whose chunk is no whole number of records of 40 bytes -
  hides nothing, and the log says which. `-no_hom` leaves the file out. `rs_occ_draw` and `rs_hom_depth_draw` (debug
  builds) show the mesh and the tiles.
- The suite `occlusion` holds the picture to rays through every triangle; `occlusion_bench` prints the time of a picture and
  of a question.
- `IRender::BoxMayBeSeen` asks it for the engine: it waits for the frame's job. The far squads are asked about by it.

### 18.2 Two bodies for one

An object may show a share of its pixels only (`vis_data::share`), by the dither of the draw distances. With `vis_data::rest` it
shows the pixels another of the share left over leaves: a figure of `EFFECTS.md`, "Life beyond the online radius", and the object that takes over from
it make one whole body between them. A skinned model that shows a share is drawn by one level of detail, for the
passage from level to level uses the same dither. A model that goes back to the pool is whole again.

## 19. The surface of a pixel

- **The normal** is octahedral in the two half floats of the position target's xy (`gbuffer_pack.h`,
  `gbuf_pack_normal` / `gbuf_unpack_normal`; four at once for a gather: `gbuf_unpack_normal_z`), its pole on the axis to
  the camera: every normal that faces the camera lies in the inner diamond, where the code is continuous and a half
  float the finest. The error over the sphere is 0.015 degrees on average and 0.06 at most, and the same at grazing
  angles. The unpack returns a unit normal whatever length was packed. A shader reads a normal by these functions
  alone, never by a component.
- **The view depth** is `gbuffer_view_z(tc, s_position.z)` (`da_depth.h`; `da_view_z` by the pixel). The position target
  keeps it as a half float with the bump map's relief added, in steps of a thousandth of the distance; the hardware
  depth resolves 2 mm at 60 m and 8 mm at 125 m. Up to 16 m the stored value is the depth, because its relief is the
  detail of the occlusion and the contact shadows; from 32 m it is the hardware depth, within the stored value's own
  step, so a pass without the copy errs no more than the target did. `gbuffer_load_*` return positions made of it, and
  the marches (contact shadows, GTAO, the screen and water reflections, the snow layer) compare against the same
  function on both sides. `s_position.z` stays written for a mod's own shaders. The price is not measured: beyond 16 m
  every read is one more fetch and a position made anew, for each lamp whose volume covers the pixel and for each sample of
  GTAO. The slots are `light_vol` and `ao` (6.3); the pair is one build with a loose `da_depth.h` whose `DA_DEPTH_NEAR` lies
  beyond the far plane, on an open level at night with many lamps.
- **`s_depth_copy`**, the depth buffer as the G-buffer left it, is bound by the recorder (`CBlender_Compile::SetMapping`)
  to every pass whose shader reads it: a blender or a `.s` script names nothing. `da_depth_project` inverts the scene's
  projection for it.

**Tessellation** (`r4_enable_tessellation`; `tess.h`, `tess.hs`, `tess.ds`) splits the triangles of the models whose material
asks for it. The most an edge may be split into is the model's (`triLOD`, up to 7, by its size on the screen); each edge is
split by its own length there, one part for every eight pixels, so both triangles that share it split it alike and no
crack opens. A triangle of a few pixels stays whole. What is drawn without a limit of its own, as the cluster hierarchy, whose
draws hold many models, has the most (`R_LOD::set_LOD`): a limit of none would drop its triangles.

- **The edges stay.** What lies beyond an edge of a triangle may have another picture, so the edges are not moved; within
  the triangle the surface is rounded by the corners' normals (`TESS_PN`) and raised by the height map (`TESS_HM`).
- **Flat sides stay flat.** The corner of a box has the mean of its sides for a normal, and a curve through it would blow the
  sides up: a triangle that differs from its corners by 35 degrees takes no curve.
- **A board keeps its thickness.** The relief, 7 cm from its deepest to its highest, goes both ways from the surface, about the mean
  of its height map, and rises from an edge no steeper than one to three: what stood up at once would be a wall with the
  picture stretched over it. Its level of detail is that of the distance between the points that are raised.
- **The shadow is that of what is seen**: the shadow maps raise the surface by the same map.

## 20. Marks

Bullet holes, blood and scorch are boxes that project a picture onto what the G-buffer holds inside them
(`da_decals.cpp`; the records without the renderer: `da_decal_marks.h`). They are drawn after the scene's geometry and
the copy of its depth, before the wet and the snow passes.

- **The record.** Three half axes and a centre: x along the picture's width, y up it, z into the surface. The picture
  stands upright on a wall, turned by up to 20 degrees, and reaches as far as the mark's size to every side. The box is as
  deep as it is wide, 5 cm at least, and half that for a mark over half a metre. 4096 marks live at once: past that the
  oldest gives its place. A mark within 2 cm of one with the same picture on the same body replaces it. `r__wallmark_ttl`
  is its life in seconds, ten times that for a mark of the level while it is in view.
- **What it lies on.** A mark of the level lies in the world. A mark on a body - a door, a crate, a car, a creature -
  keeps its box in the pose the skin was made in, with the strongest bones of the face the shot met; each frame the
  bones' blended matrix and the body's own transform carry it. It is drawn in the frames its visual is, and goes with
  it. `r__wallmarks_on_skeleton` lets creatures take bullet marks; things always take them, blood and scorch with them.
- **What takes it.** The stencil says what a pixel shows (`uber_deffer.h`): 1 the level, 3 a model, 5 grass, the lights'
  markers from 7. While people and things are shown in colours of their own (`acc_marks`), bits 4 to 6 hold who an object is
  (`RenderData::mark`) during the G-buffer; `phase_marks` moves them into `$user$marks`, which `combine_1.ps` reads, and
  clears them before anything else is drawn. The level's marks are drawn on 1, a body's on 3, the first-person hands take none by their
  slice of the depth. Grass (5) takes blood alone, a mark whose picture has `blood` in its name: the box is drawn once
  more, grown over the ground as high as the mark is wide (0.3 m at most), and reddens the blades in it, the lower the more. A mark never climbs from the ground onto the body lying on it.
- **A body that comes apart** drops the marks whose bones are gone (`da_decals_remove`).
- **Panes.** The glass of a window is drawn in the forward pass and is not in the G-buffer. A mark made on one is drawn a
  second time, as the middle plane of its box (`da_decal_pane.ps`): against the scene's depth, into the albedo of what is
  seen through the pane, wherever the G-buffer holds nothing in the box, and seen from the side it was made on. Over the
  sky it shows nothing, and it leaves the normal and the gloss alone. Of a body the face the shot met says whether it is a
  pane, by its shader (`iPriority` of the forward pass). The level keeps no geometry on the processor, so there it is the
  bounds of the forward pass's visuals that hold the point, asked when the mark is first drawn. The plane is not drawn when
  a corner of the picture would hang over an open edge (`decal_rests`); beside a frame, which hides that corner, it is.
- **Blood over blood.** A picture of blood multiplied into the surface has two sources of one target (`da_decal_blood.ps`,
  `da_decal_pane_blood.ps`): what is seen through it times the picture, and its own colour for the rest. However many marks
  lie on one another, they come to the colour of deep blood (`DA_DECAL_DEEP`) and never to black.
- **The pixel** (`da_decal.h`). The place comes from the depth buffer, the normal from the nearer neighbour along each
  axis, the picture's footprint from the plane of the two, so no edge of the geometry shows in the mark and the picture is
  filtered at a grazing angle. A surface turned more than 70 degrees from the mark's begins to lose it and at 81 has
  none; the last quarter of the depth fades too.
- **The draws.** One instanced draw of boxes per picture, surface and side of the near plane, twice: the albedo under the
  blend of the mark's own shader, then the normal and the gloss (MODDING.md, "Decals with normal and gloss"). The marks on
  panes are one draw more per picture.
- **The shader of a mark** gives its first texture and its blend; its programs are not run. A mark that multiplies fades to
  the colour that changes nothing, one laid over by its alpha fades its alpha, and a shader without a blend lies over by
  its alpha.
- **The level's own marks**, the faces a level was built with, are drawn by `render_wmarks` before them, lifted off the
  surface by `r__wallmark_shift_pp` and `r__wallmark_shift_v`.
- **Ground that is dug.** After an edit of a voxel terrain the marks of the edited box with nothing under them any more go
  (`IRender::remove_static_wallmarks`).

## 21. The GPU scene (1.7.0)

- **Geometry that stands still lives in shared pages** (`Backend/GeometryPool.h`). A visual's vertices and indices have a
  place in a page of their vertex size, or of 16-bit indices; the visual's `vBase` and `iBase` are places in the page.
  Two pools (`CRenderBase`): `LevelGeometry` for `level.geom`, `level.geomX`, the pieces of a level and what cuts left of
  the visuals, `ModelGeometry` for everything a model brings. A page is made to the measure of what is announced before it
  is asked for (`expect_vertices`, `expect_indices`), 4 MB otherwise, never over 128 MB: what every device lets a storage
  buffer be. A page with nothing left in it is closed.
- **A place given back is taken again only after its last reader.** `gvk::AfterUse` calls back when the recording thread
  has passed and the device has completed every command written so far. Whatever is made of the bytes and kept - the
  acceleration structures and the bindless entries of the rays - is known by the place's serial
  (`VertexStagingBuffer::Serial`), which no other place of the run has.
- **`level.geom` counts from its own buffers' beginnings.** Who reads the file again (the clusters, the cuts, the plants
  that stand in for the stock ones) subtracts `First()` of the visual's buffer.
- **Draws that follow each other with nothing set between them are one call** (`Render/R_Backend_draws.h`). A list holds
  the draws of a pass back (`HeldDraws`); whatever changes the backend's state - a constant, the geometry, a texture, the
  winding, a target - sends out what waits first, so a call is broken where a draw needs something of its own and nowhere
  else, and the order stays the list's. The call is `vkCmdDrawMultiIndexedEXT` (`gvk::DrawIndexedRanges`); without
  VK_EXT_multi_draw the layer draws the ranges one by one and counts them by the base instance. The statics
  (`render_static_items`) and the moving objects (`render_matrix_items`) of the view, the lamps' faces, the sun's cascades
  and the parallel recording go this way. The sorted lists, the HUD and the emissive parts are drawn one by one.
- **A moving object's draw is a record, not constants.** `DrawRecord` (336 bytes) holds the draw's `m_WVP`, `m_WV`, `m_W`,
  `m_WVP_nojit`, `m_WVP_prev`, `L_material` and the cube of its ambient light, bit for bit what the constants of those
  names hold; `DrawPlace` (64 bytes) its `m_WVP` alone, for the shadow maps. The records of a call lie in the frame's
  upload memory, a constant of the call (`da_draw_records`, `da_draw_places`) says where, and the vertex shader takes its
  own by the draw's index (`shaders/r3/da_draw_record.h`): `deffer_model_flat.vs`, `deffer_model_bump.vs`,
  `shadow_direct_model.vs`, `shadow_direct_model_aref.vs`. Which path a pass takes is said by its shader alone: one that
  names none of the two constants - the forward shaders, whose order of drawing is theirs, and any shader of a mod - gets
  every matrix by its name, a draw at a time.
- **A model's pixel shader reads nothing of the draw's**: how wet the object is comes from the vertex shader (`bind.w`),
  the material of the pass from `da_pass_material`, a constant of its own.
- **Statics have no records**: their world is the identity and their light is baked in the vertices and the lightmaps. The
  rays gather the same parts of the scene (`SceneParts`) into the acceleration structures with transforms of their own.
- **The clusters' draws of a pass** are one indirect call for each run of vertex buffers in one page (CLUSTERS.md).
- **What culls where**: the clusters and the plants on the GPU, where a unit is thousands of triangles or thousands of
  instances; the flat leaves of the level, the trees no plant replaced and the parts of objects on the CPU (section 18),
  where a view is a few hundred of them, their lists decide what the passes set, and their order is what the depth test
  lives on. Such trees are drawn instanced from the lists (`render_tree_batches`).
- `stat_memory` lists the pages of both pools: their size, what is held, and the free parts.

## 22. Quality presets

`_preset` (Minimum, Low, Default, High, Extreme) is one ladder: a step up is seen and paid for with the GPU's time and
its memory, a step down gives both back. Minimum is a whole picture: the sun and its shadows, ambient occlusion, trees and
grass, the effects, the rain and the marks are in all five. Outside the ladder are the upscalers, frame generation, ray
tracing and everything of taste on the options page. The distance of the grass and the anti-aliasing (`r__aa`: FXAA on
Minimum and Low, SMAA on Default and High, TAA on Extreme) have rows of their own there, which a new preset sets and the
player may move after it; both are saved.

**Where the numbers are.** `xrRender_apply_preset` runs them in this order, when a preset is chosen and whenever the
renderer comes up:
1. `engine_quality_every` (`configs\engine\quality_presets.ltx`): what all presets have alike. A line of an older user.ltx does not
   stay - the three lower presets once switched the sun off;
2. `rspec_minimum|low|default|high|extreme.ltx`: the settings a preset differs in and mods know. A file of a mod may name
   any command, what the first step set too;
3. `configs\engine\quality_presets.ltx`: `engine_quality_presets`, a line a setting with its five values, and
   `engine_quality_look`, the look every preset has (`kPresetLadder` and `kPresetLook` name the variable of each line), and
   the columns that lie with their modules: the blades (`da_grass_blades.cpp`, GRASS.md), the trees and bushes (`da_trees.cpp`, TREES.md), the snow
   (`da_snow.cpp`, `da_ground.cpp`, SNOW.md), the prints (`da_prints.cpp`), the texture streaming
   (`da_texture_stream.cpp`). These are never saved: a line of the console lasts until the next start. They start as
   Default has them, which is what the console gives as their defaults.

`r__preset_kept` says whether what the file set still stands; the options page shows "own settings" when it does not.
`gvk_shader_options.inl` names what each preset compiles its shaders with and changes with the ladder: the suite `console`
compares the two.

| Setting | Minimum | Low | Default | High | Extreme |
| --- | --- | --- | --- | --- | --- |
| **Textures**: `texture_lod` | 3 | 2 | 1 | 0 | 0 |
| texels a pixel the streaming asks for | 2 | 3 | 4 | 4 | 4 |
| `r__tf_aniso` | 4 | 8 | 8 | 16 | 16 |
| **Relief**: `r2_detail_bump` | off | on | on | on | on |
| `r2_steep_parallax`, `r4_enable_tessellation` | off | off | off | on | on |
| **Scene**: `rs_vis_distance` | 0.6 | 0.8 | 1 | 1.25 | 1.5 |
| `r__geometry_lod` | 0.3 | 0.5 | 0.75 | 1 | 1.5 |
| `r__optimize_static_geom` | medium | low | off | off | off |
| `r__voxel_detail` | 1 | 1 | 1.25 | 1.5 | 2 |
| `r__aref_quality` | 180 | 160 | 128 | 110 | 100 |
| spent cases / pieces of broken things | 32 / 48 | 64 / 96 | 128 / 160 | 192 / 256 | 256 / 384 |
| `r__wallmark_ttl` | 20 | 30 | 40 | 50 | 60 |
| **Trees**: the share of their leaves drawn and held | 0.4 | 0.55 | 0.7 | 0.85 | 1 |
| height of a tree that becomes a billboard (px) | 130 | 105 | 90 | 80 | 72 |
| sun cascades the trees cast into | 2 | 3 | 3 | 3 | 3 |
| **Grass**: radius (m), its own row | 60 | 90 | 105 | 133 | 200 |
| blade records | 192 k | 256 k | 400 k | 640 k | 1152 k |
| **Sun**: map | 1024 | 1024 | 1536 | 2048 | 3072 |
| cascades (m): grass and middle / far | 40 / 160 | 50 / 200 | 60 / 240 | 75 / 300 | 95 / 360 |
| the middle and the far map are kept (ms) | 50 | 33 | - | - | - |
| `r2_sun_quality` | low | medium | high | ultra | extreme |
| contact shadows `r__sss` / steps | - | - | - | 0.6 / 8 | 0.7 / 16 |
| the hands' own map / the player's shadow | - / - | - / yes | - / yes | - / yes | yes / yes |
| **Lights**: shadowed faces a frame | 4 | 16 | 32 | 48 | all |
| `r2_ls_squality` / `r2_slight_fade` | 0.5 / 0.2 | 0.65 / 0.4 | 0.8 / 0.6 | 0.9 / 0.8 | 1 / 1 |
| grass in their maps, `r__light_details` | off | off | off | on | on |
| **Ambient occlusion**: slices | 2, half size | 1 | 2 | 2 | 3 |
| **Reflections**: `r__ssr` | off | off | off | Low | High |
| water: distance (m) / rows of waves | cube / 2 | 150 / 4 | 250 / 6 | 350 / 8 | 500 / 8 |
| water: ripples / caustics / below the surface | 256 / - / 1 | 256 / - / 2 | 512 / yes / 3 | 512 / yes / 3 | 1024 / yes / 4 |
| **Air**: volumetric light, `r2_sun_shafts` | off | off | low | medium | high |
| shafts in screen space, `r2_sss_enable` | off | off | off | on | on |
| clouds | flat | flat, lit | flat, lit | volume | volume, more steps |
| `r3_volumetric_smoke` | off | off | off | on | on |
| **Effects**: `r__effects_budget` / `r__effects_quality` | 1 / 0 | 1.5 / 0 | 2 / 1 | 3 / 2 | 4 / 3 |
| `r2_soft_particles`, `r2_soft_water` | off | on | on | on | on |
| **Rain**: tier / wet surfaces (m), map | 1 / off | 1 / 30, 512 | 2 / 45, 1024 | 3 / 65, 1024 | 4 / 90, 2048 |
| puddles (m) / what they mirror | 20 / - | 40 / - | 60 / sky | 90 / world | 120 / world |
| drops on the visor (cells) | - | - | 512 | 768 | 1024 |
| **Picture**: `r__aa`, the player may change it | FXAA | FXAA | SMAA | SMAA | TAA |
| local exposure | off | off | on | on | on |
| variable rate shading | off | off | off | on | on |
| **Sound**: `snd_cache_size` (MB) | 64 | 64 | 96 | 96 | 96 |

The other columns of the snow, the prints and the grass stand in the documents of their modules.

**What the memory follows.** Textures by `texture_lod`, which leaves out up to two mips and never goes under 512 texels on
the larger side (`kept_side` of `[engine_surface_textures_detail]`), and by the streaming's texels a pixel; the plants' leaves, of which the card
holds the preset's share alone; the sun's maps; the effects' buffers, which grow by a quarter; and the targets, which are
there while their effect is on: the clouds' volume, the hands' shadow, the reflections, the occlusion's and the froxels'
histories, the visor. A preset chosen in the game takes effect with `vid_restart`, which the page asks for; the leaves are
made again at the next frame, and `texture_lod` counts for what is loaded after it, whole at the next level.

**Measured** (`tools/qa/stand/Measure-Presets.ps1`: RTX 3070 Laptop, 8 GB, 2560x1440, no upscaler, no ray tracing, each
preset with its own anti-aliasing; the GPU's ms a frame / FPS at the save `qa_pedro`, and the most dedicated memory of the
run). A step up costs 1.2 to 1.35 times the GPU's time and 1.1 to 1.25 times the memory: Extreme is 2.7 times Minimum's
time and 1.9 times its memory. The level's geometry and the driver's own share are alike for all.

| | Minimum | Low | Default | High | Extreme |
| --- | --- | --- | --- | --- | --- |
| Noon | 5.68 / 161 | 6.92 / 133 | 8.74 / 110 | 11.81 / 84 | 15.33 / 65 |
| Storm at night | 5.15 / 178 | 6.42 / 143 | 7.80 / 123 | 10.33 / 96 | 12.49 / 79 |
| Open land in July | 7.16 / 133 | 8.63 / 113 | 10.94 / 90 | 14.18 / 70 | 19.11 / 52 |
| Memory (MB) | 2319 | 2595 | 3042 | 3828 | 4330 |
