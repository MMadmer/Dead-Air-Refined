# The program that gave the renderer its own tree

From 2026-12-08 to 2026-12-10 the Vulkan renderer moved from a layer that imitated Direct3D 11 to `src/Layers/Vulkan`, with an
interface, shaders, images and mathematics of its own. What stands is described in `../vulkan-native/ARCHITECTURE.md`; what the
speed wave tried and refused is in `../vulkan-native/PERF_DESIGN.md`.

## What it started from

497 files and 160,230 lines were compiled into the renderer; 153 of the files named DirectX, in 837 calls of 121 methods over 44
interfaces, most of them through 210 aliases of our own. The layer below was 18 files and 21,062 lines, 18 of whose classes
derived from a Direct3D or DXGI interface. The aliases are what made the move possible in steps: the interface got its own
names first, then its own types, and no bridge between two sets of types was ever written.

## What it gave

On the reference frame Vulkan went from 34.7 to 43.1-43.9 frames a second, DirectX 11 standing at 35.9-36.0. The picture stayed
inside the spread of two runs of one build. DirectX 11 and 12 left with 1.7.0.

## Rejected, and why

| Idea | Why not |
| --- | --- |
| One pipeline state object made per shader pass, in place of a search per draw | There is no search per draw. A pipeline's description is made again only when a call changed it, it is compared with the bound one before anything is hashed, and blend, rasteriser and depth states are dynamic: 428 pipelines are bound in a frame of 1,410 draws and none is made after the first frames. The frame was the graphics card's (22.7 of 22.8 ms), so nothing could be measured in return for changing every blender |
| Taking the temporal shaders of the sibling engine one by one | Screen spaces and sizes of resources disagree without the whole contract; the upscalers came with a contract of our own (`../VULKAN_RENDERER.md`, section 5) |
| One upscaler's result as a proof for the others | Each reads motion, depth and exposure in its own way |
| A render scale or another picture by default | The native picture is what everything is compared with |
