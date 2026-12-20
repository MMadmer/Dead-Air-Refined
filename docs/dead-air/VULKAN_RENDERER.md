# Vulkan renderer (R6, 1.6.0; recording thread 1.7.0)

Status: shipped in the 1.6.0 tree (16.10.2026). The third renderer module next to DirectX 11 (R4) and
DirectX 12 (R5, `DX12_RENDERER.md`); same render code, same shaders, same look.

## 1. Decisions

- **One render code, three modules.** `xrRender_R6.dll` compiles `xrRenderPC_R4/sources.cmake` like R4
  and R5, with `XR_VULKAN` and `XR_NATIVE`. It links `xrVulkan` (`src/Layers/xrRenderVK`), a Vulkan 1.3
  backend that implements the D3D11 interfaces the renderer uses: devices, contexts (immediate and
  deferred), resources and views, state objects, queries, the swap chain. Every effect that exists on
  DirectX 11 exists on Vulkan by construction. `vulkan-1.dll` is loaded at runtime, so the module loads
  where Vulkan is absent.
- **Menu choice "Рендер: DirectX 11 / DirectX 12 / Vulkan"** (`renderer renderer_r6`, `-r6`), applied at
  the next start. `xrvk::ProbeAdapter` decides whether the adapter can run it (Vulkan 1.3 with dynamic
  rendering, synchronization2, timeline semaphores, format-less storage images and the D3D11 feature
  level 11_1 core features). A device that fails at start falls back to DirectX 11 for the next start
  (`xrRender_vulkan_failed`).
- **Upscalers** as on the other renderers: NVIDIA DLSS / DLAA through Streamline's Vulkan path, AMD FSR
  through the signed Vulkan DLLs of the AMD FSR SDK 2.4.0 (`Externals/fidelityfx-sdk`: FSR 4.1 on RX 6000 and
  newer, FSR 3.1.6 elsewhere), Intel XeSS Super Resolution through `libxess.dll` (the device is made with the
  extensions and features XeSS asks for, `DeviceCreateInfo::deviceRequirements`), the engine's TAA otherwise.
  **AMD FSR frame generation** through the same SDK and **NVIDIA DLSS frame generation** (2x to 6x) through
  Streamline (section 7).
- **Ray tracing** (the RTX section: reflections, sun shadows, occlusion) as on DirectX 12, from the same scene
  and pass code (section 8).
- **NVIDIA Reflex** and its PC latency stats through Streamline's Vulkan path (`VK_NV_low_latency2`, section 9).
- Not on Vulkan: async compute (section 9). Its setting is kept for the renderer that has it.
- **Model geometry keeps the stock OGF** (measured 11.12.2026, `l01_escape`, rig of section 11): the level's
  vertex and index buffers are 110 MB of the 7 GB the process holds after the load and are read in 0.33 s of a
  load of some 25 s (the trees and bushes of that build, generated at level load, took 18 s of it); the models are 1.25 GB of the 19 GB of
  archives. A compressed form (meshoptimizer's codecs, quantised vertices, meshlets) would save at most half of
  that disk and a tenth of a second, while every player downloaded the models again and every reader of the
  models read a second form for good. Meshlets have no consumer: the renderer draws through vertex shaders.

## 2. xrVulkan architecture (details in `vk_layer.h`)

- **Video memory full.** A device resource the driver refuses (`VK_ERROR_OUT_OF_DEVICE_MEMORY`) goes to a system-memory
  type its requirements allow (`MemoryAllocator::SystemTypeFor`), read by the GPU over the bus, as a D3D11 driver pages
  out by itself; the heap is marked full until memory of it goes back, so the driver is not asked again for every
  allocation (1.6.2: a 2 GB card failed the level load, then the render targets).

- **Device and queues.** One graphics queue, an async compute queue and a transfer queue where the
  family exists (`-vk_no_async`, `-vk_no_transfer`), and two more graphics-family queues for FSR frame
  generation's presenter. Creation-time uploads go through the transfer queue; the engine's async compute
  passes (`da_async.cpp`) run on DirectX 12 only so far.
- **Frames.** One timeline semaphore; three frames in flight (`kFramesInFlight`). Pools, upload pages,
  dynamic buffer versions and deferred releases are tagged with the frame and recycled when its value
  completed.
- **Command recording.** The immediate context records one command buffer, submitted at the engine's
  event query (its throttle point, so the GPU gets the frame's start early) and at Present. Deferred
  contexts record their own command buffers on the renderer's worker threads (sun cascades, rain, HUD
  shadow); `ExecuteCommandList` stitches them in with the layout requirements they collected.
- **Recording thread (1.7.0).** The immediate context the engine sees is a front (`vk_front.cpp`) that writes
  every call into a stream of 32 KB chunks (`vk_stream.h`); a thread of its own runs them on the real immediate
  context, so the barriers, pipelines, descriptor sets and Vulkan calls run beside the engine's thread, which
  pays a few dozen nanoseconds per call (`-vk_no_rthread` records on the engine's thread as before). The front
  keeps what the engine reads back without waiting: dynamic buffer versions and their CPU pointers (Map with
  DISCARD and NO_OVERWRITE), frame upload memory, and the positions of queries and staging copies - a Map of
  staging data for reading waits for the submission that wrote it, GetData for the query's own. A Get* call,
  a Map that writes staging memory, the native handoff (`BeginNative`), a swap chain resize and the shutdown
  let the thread catch up first. Present is a command too, and the writer stays at most one frame ahead of the
  thread: the engine's per-frame rings and the deferred contexts' pools count on frames ending in turn. An
  object released while a command still names it is buried (`Device::Bury`): destroyed after the chunk handed
  over after its last Release, and only if no binding the thread made since holds it (D3D11 lets the engine
  release a view right after binding it; 1.7.0 QA: without that check the heap broke in the first frames).
  A deferred context records at the moment of the call, so it reads the same versions the writer does: it
  binds and maps a dynamic buffer through the writer's view (`Resource::Version(ahead)`), never through the
  one the thread replays. The engine's shared vertex and index streams are mapped through the front and drawn
  from deferred contexts too (the sun's accumulation is recorded into a cascade's context): bound through the
  thread's view, the quad came from the version of before the last DISCARD until the thread caught up, and the
  sun's light dropped out for two frames in ten (1.7.0 QA, `tools\qarame_flips.py`). A version such a context
  makes itself is carried by its command list (`CommandList::renames`, `retired`): the thread takes it as its
  own when the list executes, and what the list replaced is retired there, after the draws that read it.
  The engine's CPU/GPU throttle (`R_sync_point::Wait`) sleeps on the timeline semaphore (`xrvk::WaitQuery`)
  instead of polling GetData: a core spinning there took power that a laptop's GPU shares with the processor.
- **State.** Dynamic rendering (a target change ends the rendering, clears fold into load operations),
  extended dynamic state 1-3 and dynamic vertex input where present (`-vk_no_eds3`,
  `-vk_no_vertex_input`), so the pipeline key is the shaders, the attachment formats and the topology
  class. Pipelines are built through graphics pipeline libraries with fast linking (`-vk_no_gpl` for
  whole pipelines) and persist in `appdata/shaders_cache_grizzly/r6/pipelines.bin` (written as a level's precache
  ends and at shutdown, 1.6.2). The pipeline prewarm (1.6.2, `vk_prewarm.cpp`) journals every graphics pipeline
  by content in `r6/pipelines.journal` (the shaders' content hashes, the D3D11 descriptions of the input layout,
  blend and raster states, the formats, and per pipeline the device's dynamic-state features: another set keys
  the same draws otherwise) and, as the level's shaders were created, the precache starts and ends, builds those
  of this device's features whose shaders all exist on 1-6 below-normal threads through `PipelineCache::Graphics`:
  the states are made again through the device and must hash to what the pipeline had, the libraries compile
  early, the fast link is ready and the optimizer links the optimized one. A driver that faults in that link (seen
  on AMD 26.11.2) costs the session its optimizations, not the game: the fast-linked pipelines stay, and the
  pipeline cache it was in is neither used nor saved any more. The rules of the DirectX 12 journal
  hold (no cached failure, the stamp at a context's first draw, 48 sessions); the release's journal
  `gamedata/shaders_cache_pack/r6/` is merged in once per device. QA (the meadow without `pipelines.bin`): 175
  pipelines built by the contexts during the load, 41 with the journal. A context looks its
  layouts and pipelines up in small direct-mapped tables of its own (the device's caches take a lock), and a
  description equal to the bound pipeline's - shaders, state objects and their contents - needs no lookup.
  A rate image going away keeps the rendering (it stays attached, the combiner ignores it): a lamp's
  stencil mask and its light pass used to end and begin one twice per lamp.
- **Bindings.** One descriptor set per shader stage, written through an update template; constant
  buffers are dynamic uniform buffers, so a new version of a buffer only moves an offset. Sets with the
  same contents are reused across frames: a context keeps them by content until a view, sampler, buffer or
  acceleration structure is released (`Device::descriptorEpoch`) or 16384 are kept; their pools then wait for
  the frames that bound them and are reset for the next sets. Null descriptors (`VK_EXT_robustness2`) stand
  in for unbound slots.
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
- **Queries.** Occlusion and timestamp results are read as soon as the GPU wrote them (availability),
  not when their submission ends; an event query completes with its own submission.
- **Memory.** Own allocator with dedicated allocations for render targets; dynamic data in resizable
  BAR memory where available (`-vk_no_rebar`). Blocks of 64 MB, a request placed in the smallest free range that
  holds it (best fit: the large ranges stay whole for the large resources); what holds the memory is section 13.
- **Native API (`vk_api.h`).** Indirect draws with a GPU count, mesh shaders, variable rate shading,
  the UAV overlap hint, persistent staging pointers, video memory budget, and the image/command buffer
  handoff an SDK records on (`PrepareNativeImage`, `BeginNative`, `EndNative`, `GetNativeDevice`).
  `RunNative` runs a piece of work where the immediate context's commands are recorded, in their order: on the
  recording thread when the engine writes ahead (the call returns at once, and what the work refers to must live
  until it ran), else on the calling thread; the work gets the context the native calls take there without waiting
  for the stream. `BuildAccels` builds several acceleration structures in one command.

## 3. Shaders

- **One source, two binaries.** Every shader compiles through DXC twice from the same text and defines:
  DXIL (its reflection gives the signature, the constant layout and the registers) and SPIR-V
  (`-spirv -fspv-target-env=vulkan1.3 -fvk-use-dx-layout`, D3D's base vertex/instance and
  `SV_Position.w`, register shifts per class). They travel together in one container; the layer matches
  SPIR-V variables to registers by name (`vk_spirv.cpp`) and patches the bindings.
- **`GRIZZLY_SPIRV`** is defined for the SPIR-V compile only (the DXIL twin keeps the reflection without
  SPIR-V-only declarations); `GRIZZLY_VULKAN` and `GRIZZLY_DXC` for both.
- **What SPIR-V does worse than DXIL, and how the shaders avoid it** (measured on the pinned scene of
  section 9):
  - A byte address buffer's `Load4` / `Store4` becomes four 32-bit accesses. `da_raw_buffer.h` gives the
    same storage buffer a `uint4` view (`<name>_v4`, bound to `<name>`'s register by the layer) for the
    16-byte records: the grass generation 2.25 -> 2.13 ms.
  - DXC's SPIR-V path does not unroll a loop with constant bounds on its own (FXC and DXIL do). Hot loops
    carry `[unroll]`: the extreme shadow filter summed its 11x11 weight table per pixel in a loop
    (sun 3.16 -> 2.90 ms).
- RWTexture formats: storage images take the view's format (`-fspv-use-unknown-image-format`); a shader
  with image atomics compiles again with its HLSL types' formats.

## 4. Presentation

- The frame renders into a layer texture behind `GetBuffer(0)`; Present submits the frame, acquires a
  swap chain image and copies into it, so only that copy waits for the display.
- Three images. Vsync (`rs_vsync`): FIFO for On, FIFO_RELAXED for Adaptive where the surface has it,
  IMMEDIATE (else MAILBOX) for Off; `VK_EXT_swapchain_maintenance1` switches between FIFO and IMMEDIATE
  per present without a new chain (FIFO_RELAXED switches with nothing, so a change recreates it).
- Pacing (`src/Layers/xrRender/present_pacing.h`, shared with DXGI): with `VK_KHR_present_wait` a vsync'd
  present waits for the previous present to reach the display while frames keep up with the refresh, for
  the one before it while they come slower (`DX12_RENDERER.md`, vsync pacing).

## 5. Upscalers

- **DLSS** (`da_upscaler_dlss.cpp`, `da_streamline.cpp`): Streamline's Vulkan integration by manual
  hooking. Before the instance exists `slGetFeatureRequirements` gives the extensions, the 1.2/1.3
  features by name and the extra queues (`xrvk::ExternalRequirements`); after the device
  `slSetVulkanInfo`; the swap chain calls and image creation go through `sl.interposer.dll`'s exports.
  Resources are tagged as image, memory, view and layout. The reactive mask is R16F on Vulkan
  (Streamline's Vulkan format table has no R8_UNORM). The evaluate runs through `gvk::RunNative` on the recording
  thread, so the engine's thread does not wait for that thread each frame; an evaluate that fails is reported by the
  next one, a frame late. Every call Streamline does not state thread safe - the evaluate, the feature's options and
  optimal sizes, its release, Reflex's options - is made under one lock (`da_streamline_serial`): the engine's thread
  asks the others while the recording thread evaluates.
- **FSR 3.1** (`da_upscaler_fsr_vk.cpp`): `amd_fidelityfx_vk.dll` by absolute path, ffx-api upscale
  context on the layer's device, dispatched on the immediate command buffer between `BeginNative` and
  `EndNative`. ffx-api resolves extension aliases of core entry points (`vkGetBufferMemoryRequirements2KHR`)
  that a 1.3 device without those extensions answers null for, so it gets a resolver that falls back to
  the core names and stubs the debug labels.

## 6. Console and launch switches

| Switch | Effect |
| --- | --- |
| `-r6` | start on Vulkan (the menu's choice is saved as `renderer renderer_r6`) |
| `-vkdebug` | validation layer (Vulkan SDK), debug names, ffx-api debug checking |
| `-vksync` | synchronization validation as well |
| `-vkstats` | the layer's work counters per frame and per engine scope, target creation flags, and the GPU's working time against its idle time between submissions (timestamps at the start and the end of every submission) |
| `-vklabels` | debug labels for capture tools |
| `-vk_no_async`, `-vk_no_transfer`, `-vk_no_eds3`, `-vk_no_vertex_input`, `-vk_no_rebar`, `-vk_no_vrs`, `-vk_no_ms`, `-vk_no_gpl`, `-vk_no_multidraw`, `-vk_no_d24`, `-vk_no_rthread` | switch a capability off to test its fallback |
| `-vsync_strict` | every vsync'd present waits for the previous one (all APIs; for pacing comparisons) |
| `r__gpu_capture` | a RenderDoc frame capture on any API |
| `r__vram_census` | the video memory by kind and by creator, the largest resources, and the textures loaded for drawing that no pass drew (section 13) |

## 7. Frame generation

The manager (`da_framegen.cpp`) hands a backend the depth, the motion vectors and the hudless frame (the 3D frame
before the interface is drawn on it), from which the interface is told apart: it is shown as drawn, never
generated. Frames are generated wherever a 3D scene is drawn, whatever interface lies over it - a menu, the
console, the PDA: the hudless frame keeps the interface out of them. A menu without a scene and the loading screens
generate nothing. Both backends generate **beside the next frame**,
so the hudless frame is kept twice, by turns, in a target both queues own. Rates on the reference machine (RTX 3070
Laptop, the player's settings, DLSS Quality, no frame limit, the card fully loaded):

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
  generate (`numFramesToGenerateMax`) and put away.
- **The swap chain** is Streamline's, through `SwapChainProvider`. The present is made under the layer's queue lock
  (`PresentsUnderQueueLock`): the plugin submits to the presenting queue inside it. It takes queues of its own from
  the device, native optical flow among them (`VK_NV_optical_flow`). The semaphores a present waits for are
  destroyed after the chain, when the whole device is idle.
- **Beside the next frame**: `eBlockNoClientQueues`, with every input tagged `eOnlyValidNow`, so the plugin keeps
  copies and the next frame may write the targets.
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
- **GeForce RTX 20 and 30.** NVIDIA's runtime refuses them. On Vulkan, Universal MFG Unlocker
  (`Externals/mfg-unlocker`, `MFGUnlocker.dll`) changes that in the game's own process: it is loaded before
  `slInit`, on these cards alone (`rtx_without_frame_generation`: the GPU's architecture from NvAPI), and only when
  a DLSS multiplier is chosen, because it adds about 7 s to the start. Until then `r__caps` says `dlssg_next=1`: the
  options offer the multipliers and ask for a restart. The unlocker's own window and log are turned off in
  `RTX40MFG-UI.ini`, which the engine writes beside the executable; where it cannot be written the module is not
  offered. The engine counts there, in `[Grizzly]`, the starts in which the unlock did not work: refused by the
  runtime, or twice without an answer, it is not offered or tried again before the driver or the game changes. Cards that run frame generation natively never load it. Without the file the game offers what NVIDIA's
  runtime does.

### 7.2 AMD FSR frame generation

AMD FSR frame generation (`r__framegen st_fg_fsr`, `da_framegen_fsr_vk.cpp`), the manager shared with DirectX 12
(`da_framegen.cpp`):
- **The queue.** The generation runs on the compute queue (`allowAsyncWorkloads`).
- **The swap chain.** FFX's frame interpolation swap chain takes the place of the layer's VkSwapchainKHR through
  `xrvk::SwapChainProvider`: the layer keeps the surface, the back buffer and its copy into the acquired image;
  FFX creates the chain, lists its images, acquires and presents, a generated frame between every two rendered
  ones, from its presenter thread on two graphics-family queues the device keeps for it
  (`DeviceCreateInfo::presentQueues`). FFX submits to the layer's graphics and compute queues under the layer's
  locks (`xrvk::SubmitToQueue`). The UI composition runs on the present queue.
- **One context, several chains.** A resize or a vsync change destroys the chain and makes the next one under
  the same swap chain context (FFX holds one chain at a time); only the chain that ends frame generation takes
  the context with it.
- **Streamline.** The runtime makes and presents its real chain through its own imports of `vulkan-1.dll`; where
  Streamline runs they are pointed at its interposer (`da_ffx_vk_route_swapchain`), so its per-frame bookkeeping
  sees every present and DLSS upscaling runs under the generation (the DirectX 12 twin makes FFX's chain through
  Streamline's factory).
- **Per frame:** configure, then prepare on the immediate command buffer (depth, motion vectors, the camera); the
  generation dispatch runs inside the present, through the swap chain's callback. The UI is told apart from the
  scene by the hudless copy (PrepareV2 of the AMD FSR SDK 2.4, with the reset flag and the camera).
- Measured (RTX 3070 Laptop, DLSS Balanced, vsync): 1213 presents for the first 600 generating frames; 52-53
  rendered frames per second with the generation against 61.6 without it, so about 105 on the screen.
- **The presenter's pacing.** By default it waits out its pacing on the performance counter, a core spinning
  (62-72 % of a core with FidelityFX SDK 1.1.4). The AMD FSR SDK 2.4 runtime takes the hybrid wait and the fence
  waits on Vulkan as on DirectX 12 (`FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING`; on DirectX 12 the
  presenter and interpolation threads went from 2.46 to 1.50 cores busy).

## 8. Ray tracing

The RTX section of DirectX 12 (`docs/dead-air/dx12-features/dxr.md`): sun shadows, ambient occlusion, reflections
on water and puddles and of glossy surfaces (dxr.md 3.9, after DOOM Eternal), moving objects and pre-skinned characters, traced by inline ray queries in compute passes
(`VK_KHR_ray_query`, `VK_KHR_acceleration_structure`).
- **One scene and pass code for both APIs.** `da_rt_scene.cpp` and `da_rt_passes.cpp` work through the lane's
  objects (`da_rt_native.cpp`, `da_rt_device.h`): native buffers, acceleration structures, builds with their
  compacted sizes, compacting copies, bindless slots, upload memory by address. DirectX 12 runs them on
  xrD3D12's native resources, Vulkan on xrVulkan's (`vk_raytracing.cpp`).
- **Binding model.** The passes are compute dispatches of the D3D11 path, so the layer orders their inputs and
  outputs like any other dispatch: inputs t0-t15, the scene at t16 (an SRV over the top level's storage),
  outputs u0-u7, constants b0, the root signature's static samplers as sampler states s0-s3. What D3D11 has no
  word for: the device's bindless set (descriptor indexing with updates after bind, 2D textures and raw buffers
  in one index space), which the shaders declare at `[[vk::binding(n, 7)]]` and the layer moves to set 1 of the
  compute layout; the geometry and instance tables and the skinning source, palette and output, read and
  written by device address from a push-constant block (`GRIZZLY_SPIRV` in `rt/rt_common.hlsli`,
  `vk::RawBufferLoad` / `RawBufferStore`).
- **Synchronization.** What the passes read by address or through the bindless set the layer cannot see:
  builds, compacting copies and the pre-skinning write are ordered by full barriers (`xrvk::AccelBarrier`), the
  scene's textures go to their read layout when they changed (`xrvk::RequireRead`, `TextureWriteGeneration`).
  A section takes the frame's render targets off while it runs and puts them back: the passes read the depth the
  frame still has bound as its depth target, and D3D11's rules read an input bound for output as null (the
  occlusion then took every pixel for sky and traced nothing; the native DirectX 12 section never sees the rule).
- **Objects.** Every acceleration structure in a buffer of its own (256-byte aligned, as the scratch), compacted
  sizes through a query pool, the empty scene a built top level without instances, frame data (instances,
  per-frame tables, bone palettes) in the context's upload pages by address. Vertex and index buffers carry the
  build-input and storage usages, so the level's own buffers feed the builds and the bindless slots as they are.
- **Vulkan's own passes** (dxr.md 3.3, 3.5, 3.6, 3.9, 3.15, 3.16): the filters' guide (`rt/rt_guide.hlsl`), the
  occlusion traced on one pixel of each 2x2 block on High and Ultra and rebuilt by `rt/rt_ao_temporal.hlsl`, its
  guided filter as a compute pass (`rt/rt_ao_filter.hlsl`), the GI temporal pass's group-memory tile, the glossy rays'
  alpha test by footprint, the GI's lamps in one pass, the top level updated in place, the characters skinned in one
  dispatch. `r__gpu_log`'s `[gpu.rt]` line splits each ray tracing slot into its dispatches (`rt_scene_skin`,
  `rt_scene_blas`, `rt_scene_tlas`, `rt_sun_trace`, `rt_sun_temporal`, `rt_sun_filter1/2`, `rt_ao_trace`,
  `rt_ao_temporal`, `rt_ao_upsample`, `rt_ao_filter`, `rt_gloss_trace`, `rt_gloss_temporal`, `rt_gi_trace`,
  `rt_gi_temporal`, `rt_gi_cache`, `rt_gi_filter1..3`) and the time none of them covers.
- **Requirements:** ray query with acceleration structures, buffer device address, 64-bit integers, descriptor
  indexing with updates after bind (partially bound, non-uniform indexing, 4096 slots at least); the bindless
  set holds up to 65536 of each kind. `-dx12_no_rt` switches ray tracing off on both APIs.
- **Parity with DirectX 12** (`r__rt_debug` views of the same frame, mean difference): sun visibility 0.9/255,
  occlusion 2/255 (1.5/255 with a character in front of the camera, its self-occlusion included), reflections on
  the marsh 7/255 (the ripples' timing). Validation (`-vkdebug -vksync`) reports nothing of the lane.

## 9. Reflex, and what Vulkan does not have

- **Reflex.** Streamline loads `sl.reflex` and `sl.pcl` on Vulkan too, and the device asks for what they require
  (`VK_NV_low_latency2`, merged with DLSS's requirements). The layer's swap chain calls go through Streamline's
  interposer (the `deviceProc` of the device), so the Reflex plugin puts the latency mode on every chain
  (`VkSwapchainLatencyCreateInfoNV`) and sleeps the frame on it; the presents carry the frame token's id
  (`xrvk::SetNextPresentId`), so the latency markers name the frames they belong to. The low latency mode is
  what DLSS frame generation turns on (section 7.1).
- **Async compute** (`r__async_compute`) stays on DirectX 12 (`da_async.cpp`): its auto rule picks the pixel
  passes on NVIDIA (a loss on Ampere, `dx12-features/async.md`), and the AMD and Intel GPUs it helps are not on
  the stand to verify a Vulkan path across two queues.

## 10. Measured (16.10.2026, RTX 3070 Laptop, 2560x1440 Extreme, DLSS Balanced)

Scene: `qa160 - quicksave7`, July noon, wind frozen, weather pinned to `af3_slight_clear_steady_3`
(`level.set_weather(..., true)` - an unpinned save loads a random weather, and a sunless one takes 4 ms
off the GPU frame), vsync off, 10 s of FPS; noise between runs about 1.5 FPS. All three are GPU-bound
(utilisation about 99 %).

| | DirectX 11 | Vulkan | DirectX 12 (RT off) | DirectX 12 (RT on) |
| --- | ---: | ---: | ---: | ---: |
| FPS | 62.5 | 58-59 | 57.9 | 55.6 |

Ray tracing on Vulkan (17.10.2026, the same scene with every RTX effect on at High; the laptop ran in another
power state that day, every API about a fifth slower than above): Vulkan 44.7 FPS with ray tracing, 46.4 without
it, DirectX 12 44.4 with it. On the marsh (`bolota`, reflections on the water): Vulkan 33.5, DirectX 12 32.3. GPU
passes on Vulkan: scene 0.28 ms, sun 0.6, occlusion 0.75, reflections 1.6-2.1 (DirectX 12: 0.42, 0.9, 0.86, 2.2
on the marsh).

Where Vulkan's GPU frame differs from DirectX 11's (engine timers, ms): grass generation +0.55 (SPIR-V
code of the compute shader), local lights +0.2 (a rendering ends for every spot light's shadow map and
starts again for its accumulation), VRS rate image +0.14 (DirectX 11 has no VRS); sun -0.2, shrubs -0.19,
post -0.13. The CPU is not the limit in this scene: the game thread spends about 2 ms more in rendering
than on DirectX 11 (the layer's preparation and the driver's recording), hidden behind the GPU.

Where the CPU is the limit (18.10.2026, `light_test`: the Jupiter hall at night, a hundred lamps, frame
generation off, 20 s after the load so the spawning settled, each pair in one sitting):

| | DirectX 11 | Vulkan |
| --- | ---: | ---: |
| before | 46.6 | 35.8 |
| after | 49.6 | 38.3 |

The game thread's rendering on Vulkan costs about 5 ms a frame more than on DirectX 11, the layer's own work
and the NVIDIA driver's in equal parts; what stays is the driver's share of about 1000 pipeline binds, 90
renderings and 2100 draws a frame. Both APIs gained from the environment's sky and env cubes, which made 28
shader resource views a frame (`CTexture::surface_set` of the same surface), and the exposure pair's views
made every frame (they now swap with their surfaces). With frame generation under vsync the stand rendered 31
frames a second on Vulkan against 37.6 without it (measured before these changes, right after the load).

## 11. Measured for 1.7.0 (08.12.2026, RTX 3070 Laptop, i7-11800H, 1920x1080)

Stand: `Invoke-Dx12Stand.ps1`, scenario `render_check` on `qa_pedro` (the walk outdoors), weather pinned, the
climate held at -5 C (`qa_air_temp -5`: snow on the ground), FSR, DLSS, frame generation and vsync off, 150 s.
The laptop's GPU power limit moves between runs (Dynamic Boost: 58 to 100 W, the processor's draw takes from
it), so a pair is run back to back and its clocks are logged (`nvidia-smi`); runs differ by about 2 %.

| | DirectX 11 | Vulkan |
| --- | ---: | ---: |
| before 1.7.0 | 91.8-95.1 | 79.9-84.1 |
| 1.7.0, one pair at equal power | 100.9 | 102.0 |
| 1.7.0, final pair | 88.9 (GPU limit 58 W) | 95.8 (GPU limit 86 W) |

Both APIs were GPU-bound: with `-vkstats` the GPU idles 0.03 ms a frame between Vulkan's submissions, so the
recording thread feeds it in time. The gap before 1.7.0 was the steep parallax of the G-buffer
(`sload.h`): up to 46 height reads a pixel through the anisotropic sampler cost about 2.8 ms on Vulkan, where
the driver filters exactly as asked, against about 0.8 ms on DirectX 11, where it applies its own filtering
optimisations (the G-buffer's GPU time with parallax off: 1.04 ms on Vulkan). The reads now take one explicit
level a pixel - the level the samplers' anisotropic filtering (`r__tf_aniso`) would choose, two levels blended only in the middle 40 %
between them - and the search and the self-shadow march end as soon as later steps can change nothing: the
G-buffer went from 3.84 to 1.4 ms on Vulkan and from 1.83 to 1.06 ms on DirectX 11, with no visible
difference in the stand's pictures.

What still differs (engine timers, ms, Vulkan against DirectX 11): G-buffer +0.3, snow preparation and the
snow grid +0.15 each, trees +0.16 (compute and pixel shaders as SPIR-V, and strict anisotropic filtering of
the remaining reads); lights -0.19, combine -0.24, sun shafts -0.29, light volumes -0.14, post -0.23. Not a
cause, measured: the barrier batch at the start of every deferred command list (skipping it changed nothing),
the CPU's waits (no spinning core is left on either API), asynchronous compute (no gain on this GPU).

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
  temporal antialiasing; without a temporal filter the bit is cut at one half. The other layout (`r3_gbuffer_opt off`) has no bit to spare: a set is lit there as a stock
  material of its gloss.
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
  and `_rma` (TEXTURE_MAPS.md). The set's ambient occlusion darkens what the sky lights. DirectX keeps the gloss
  and drops the metalness.
- **What lights nothing is not filtered.** The sun's accumulation (`accum_sun_near.ps`, `accum_sun_far.ps` and the
  `accum_sun_all*.ps` built on them) asks before the shadow filter whether the light is zero - the cloud's mask, the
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
  by kind and by the code that made it (the creator's address, which `sym.py` of the debug tools turns into a line), the
  largest ones by their debug names, and the textures: those loaded for drawing, those no pass bound for the last ten
  seconds and, by folder, those no pass bound since they were loaded (`CResourceManager::LogTextureUse`, the frame
  `CTexture::Apply` and the traced scene stamp). `tools/qa/water/vram_census.lua` writes it on the stand.
- **What it costs** (Cordon, Ultra, every traced effect, 2560x1440, before this section's changes): 5.7 GB of
  resources - 2.7 GB of textures, 1.8 GB of render targets, 1.2 GB of buffers, of which that build's generated trees and the
  shrubs were 0.7 GB (elements, axes, bends, the cut's lists) and their texture arrays some 0.3 GB.
- **Texture streaming** (`Render/da_texture_stream.cpp`, `.h`): a world texture loads its tail - the mips whose larger
  side is at most 128 texels, a few kilobytes - and a pass that binds it asks for the chain its nearest draw needs. As
  the scene is gathered, every object drawn tells its textures its size on the screen (its bounding sphere over its
  distance) and they want the mip that gives it four texels a pixel (the room an atlas or a stretched mapping needs);
  a pass with no gathered object behind it (a particle, a decal, a pass of its own) wants the whole chain. Two workers
  load the chains asked for from the same files (any format the loader reads), and the main thread swaps them in
  between frames, a few frames' worth at a time; until then the texture draws with the mips it has - a blur for a
  moment, never a stall. A part of a chain that does not load is asked for whole once; a whole chain that does not
  load leaves the texture with the mips it has. A level no draw
  needed for 20 seconds steps one level down, a chain no pass bound for two minutes gives way to the tail at once
  (the tail stays beside every chain); while the video memory is within 1 GB of its budget those waits are 5 and 15
  seconds, the longest idle first, until 1.5 GB is free. The precache's frames ask for what the first view needs and
  the loading screen waits for it. A texture of the traced scene's tables keeps at least its 512-texel mip
  (`CTexture::stream_floor`): a texture only the rays see asks for that much. A stock tree a SpeedTree model replaces keeps
  its tail; the trees' bake reads its whole chain for that frame alone (`CTexture::Ready`) and the stream takes it
  back. Not streamed: the interface, fonts, the sky, the lightmaps, the terrain, the details, cube maps and volumes,
  and the engine's own textures; a consumer that keeps a texture's view or surface itself (a projector, a colour
  grading map, a ray traced pass's own texture) pins its whole chain (`CTexture::Pin`).
- **A file without mips** has no tail: it loads as a placeholder - one texel, one block of a block format, of its
  colour averaged over a sample of the file, its alpha 0, so a sprite or a cut-out draws nothing - and the first frame
  a pass binds it the workers bring the whole file, which goes back to the placeholder after two minutes unbound
  (`DaTextureTail::placeholder`, `CTexture::m_noLevels`). A format whose channels the loader does not average (BC6H,
  BC7, the 16-bit and float ones) loads whole.
- **The streamed chains' blocks** (`gvk::StreamedAllocations`): the chains the stream swaps in and out live in 16 MB
  blocks of their own, so the holes they leave do not pin the blocks of the textures that stay. Once the holes add up
  to 48 MB the emptiest such block, at most half full, is emptied: its chains are loaded again into the other blocks'
  holes - never into a new block or system memory, and only when a fit of every one of them was found first - and the
  empty block goes back to the driver (`StreamedEvacuation`). The census lists the blocks by kind.
- **A season's change** (`CResourceManager::SyncTextureSeason`, `da_texture_stream_season`): a picture texture whose
  file the season moves is loaded on the stream's workers - its new tail and the level that was bound - and takes the
  old file's place between frames; the old season is drawn until then, the old file goes with the swap, and the
  temporal history starts over. The stream loads nothing else for it meanwhile; a consumer that needs its whole chain
  at once loads the new file then, and one that can wait asks for it (`CTexture::Prepare`: the stock path's far tree
  copy made again for the season, TREES.md). A video, a GIF or a sequence reloads at once, as before.
- **The snow's level fields, shells and ground window** (SNOW.md) are made by a thread of their own when the season brings
  snow and given back a minute after it melts: before the onset the level holds none of their some 120 MB.
- **What does not need its memory gives it back or never takes it**:
  - the traced lamps' visibility is two bits a lamp in one texel (dxr.md 3.12): 30 MB at 2560x1440 instead of 120;
  - the screen-space reflections' targets go after 60 frames in which the traced reflections answered, and come back
    the frame they are wanted (some 130 MB at 1440p);
  - SMAA's, the motion blur's and the fluid volumes' targets are made the first frame that draws them;
  - the shrubs' GPU cut takes the room its lists need (SHRUBS.md), not the 64 MB of the most a frame may ask;
  - the blade grass's ground window is 16 bits a texel (GRASS.md: 32 MB instead of 64 at the Maximum distance);
  - the traced scene's reserve is 256 MB, and a scene refused for memory is built once the memory is free (dxr.md).
- **The grass's ring** (`DetailManager_MS.cpp`): the stock grass's rows are copied each frame out of a ring of eight
  8 MB slots of system memory. Four were one frame short since the recording thread: the layer keeps three frames in
  flight, its writer replays up to a frame behind the game and the grass's calculation runs a frame ahead, so a moving
  camera's rows could overwrite a slot the GPU was still to copy.
- **Patterns that turn every frame** (`da_dither_frame`, `Render/da_temporal.h`): the dithers of the blades' heads, of
  cut and fading leaves, of the trees' far cards, of a set's metal bit, of the wallmarks and of a fading LOD turn their
  pattern each frame only while TAA or an upscaler sums the frames into a partial coverage. Without one (FXAA, SMAA, no
  filter) there is no pattern at all: a still one lay over leaves, marks, snow and the gun as a grid of dots, so each of
  these shaders asks `da_dither_cut` (`da_dither.h`) for its threshold and gets the noise under a temporal filter, one
  half otherwise - a hard edge at half the coverage. The contact shadows march without noise, and the sun's cascades cross
  over by weight (`da_sun_seam.h`). The motion vectors alone are no sign of a
  temporal filter: the traced effects turn them on under FXAA, and the blades' heads, the shrubs' and the trees' leaves
  then flickered pixel by pixel on every frame - the "grass blades appear and disappear" seen while walking.
