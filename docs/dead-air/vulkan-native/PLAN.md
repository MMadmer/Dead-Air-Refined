# Vulkan-native renderer: work plan (closed)

The program that gave the Vulkan renderer a source tree and an interface of its own (`ARCHITECTURE.md`), from the
DirectX surface `INVENTORY.md` counts. It ran from 2026-12-08 to 2026-12-10 in waves: P0 named the frame's GPU time,
S1, I1 and M0 wrote the shader front, the image library and the four-wide math as new files, F1 forked the shared
render sources into `src/Layers/Vulkan`, A1 put the interface under the project's own names and types, S2, I2 and M1
moved the shaders, images, math and NVAPI into the tree, E1 took the engine's own Direct3D devices away, P1-P4 were
the speed wave (`PERF_DESIGN.md`), B1 said the passes outright, and C1 was the one review. Every task is done or not
taken (section 2).

The task cards, and the tools that ran only for them (`fork_tree.py`, `strip_shared_tree.py`, `rename_api.py`, the
checks `simd_check` and `image_check`), were removed with the DirectX renderers in 1.7.0 and are in the history of the
repository; the gates (`ARCHITECTURE.md` section 10), the rename table with its header writer and the pack converter
stay in `tools/vulkan_native`.

## 1. B1 passes said outright; B2 pipeline states

`ARCHITECTURE.md` section 5.3. B1: `Context::BeginPass` / `EndPass` with attachments, load, store, clear values and
the rate image. B2: `gvk::PipelineState` made once per shader pass, so the per-draw hash of four state objects goes.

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

## 2. Ledger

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
| F1 the fork | done | (with the fork) | gate 5 PASS against three references of the build before it; the DirectX renderers' units unchanged |
| A1 stage 1: the rename | done | 2f09a4297 | gate 5 PASS; names gate: interface 976 -> 72, d3d 2239 -> 536 |
| S2 shaders into the tree | done | c6af68920 | offline: 484 shaders, constant tables, resources and bindings identical; gate 3 clean |
| I2 images, M1 math and NVAPI | done | 7ab7d866e | gate 5 PASS; the load log has no texture or shader failure |
| A1 stages 2-4: own types, no DXGI, file names | done | 014365ab5, 5fcbc7aeb, 4d4c6ee90 | gates 1-3 clean (allow-list: the DXC front, format numbers in comments); gate 5 PASS; gate 6: 35.6 FPS before it |
| E1 the engine without a graphics device of its own | done | 17ede0ab5, 89860faf8, b531ae942, da09c6c74 | the loading screens' QA on Vulkan; the renderer modules loaded on demand |
| P1-P4 the speed wave, closed | done | (with the wave) | gate 6 in the player's mode: Vulkan 43.7 FPS against DirectX 11's 35.9 (1.22); gate 5 PASS per proposal |
| B1 passes said outright | done | (with the passes) | the reference frame's command stream unchanged, 43.9 FPS, gate 5 inside the run-to-run spread |
| B2 pipeline states | not taken |  | section 1: the lookup is not per draw |
| C1 the final review | done | (with its fixes) | one pass over the whole change: a clear kept past a command list's end, the mesh draw's bound of groups, the casters of kept cascades, the depth ranges built unread, the documents' kept and not-kept lists; all fixed |
| T6 the gates of the final build | done | (with the review's fixes) | gates 1-4 clean; gate 5 PASS, the frame inside the spread of three references; gate 6 in the player's mode: 43.1-43.5 FPS over four runs against DirectX 11's 35.9 (1.20-1.21); gate 7: ray tracing at the highest quality with its three effects 22.9 FPS, DLSS 55.0, FSR 56.2, XeSS 61.4, FSR frame generation over FSR; gate 8: the two accepted reports of ARCHITECTURE.md 5.4 and no other error |

The order changed on 2026-12-09: S2, I2 and M1 ran before A1's stages 2-4, on the alias names of
stage 1, so that the project's own types replace the aliases in a tree that no longer needs
DirectXTex, the Direct3D reflection or DirectXMath, and no temporary bridge between the two type
sets is written. Baseline of gate 6 (2026-12-09, ray traced occlusion off on both): DirectX 11
36.0 FPS, Vulkan 34.7 FPS (-3.6 %); the goal is 43.2.
