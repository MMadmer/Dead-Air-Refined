# Vulkan-native renderer: inventory of the DirectX surface of `xrRender_R6`

Read-only inventory of the sources compiled into `xrRender_R6.dll` and of the `xrvk` layer, taken for the decision to give the Vulkan renderer a source tree without DirectX types. Counts come from scripts over comment-stripped, preprocessed text (see Method).

## Summary

1. Compiled into R6: 301 listed files (276 translation units, 25 listed headers), 126,351 lines (the 300 entries of `xrRenderPC_R4/sources.cmake` minus `xrRender_R4.cpp`, plus R6 `stdafx.h` and `xrRender_R6.cpp`). 196 further headers (33,879 lines) are reached by `#include`; 497 files and 160,230 lines in all.
2. 153 of 497 files mention DirectX. Mentions: 1000 interface-type, 1819 `D3D11_`/`DXGI_`/`D3D_` enum or struct, 582 other (HRESULT, ComPtr, `HW.pDevice`, `HW.get_context`, DirectXTex, DirectXMath, D3DCompile, WIC).
3. The render code names D3D11 mostly through its own alias layer (`xrRenderDX11/CommonTypes.h`, 210 aliases `ID3D*` and `D3D_*`); 877 of the mentions above are aliases. In R6 the reflection aliases resolve to the D3D12 reflection interfaces (`ID3D12ShaderReflection*`, `XR_NATIVE` branch).
4. D3D11/DXGI method call sites: 837 over 121 distinct methods (163 device/factory `Create*`, 424 context calls). Heuristic by method name and receiver.
5. Distinct interface types 44; distinct struct, enum and constant names 304; distinct `DXGI_FORMAT_*` values 55 (278 uses).
6. Native escape hatches: `vk_api.h` (430 lines) declares 56 functions, 11 structs, 3 classes and 4 enums; the render code reaches it with 162 `xrvk::` mentions in 19 files and 11 `xrnative::` calls (wrapper `xrRenderDX11/dx11Native.h`).
7. The layer `src/Layers/xrRenderVK`: 18 files, 21,062 lines; `vk_layer.h` 2168 lines, 54 top-level classes and structs, 18 of them derive from a D3D11/DXGI interface (`DeviceChild<>` bases included).
8. External DirectX-family dependencies: DirectXTex, DirectXMath, d3dcompiler (FXC), dxguid, dxgi, d3d11/d3d11_x headers, d3d12shader (DXIL reflection) and `xrD3D12` (DXC), WIC, D3D9 vertex types, D3D12 shading-rate constants. DirectStorage is linked but its code is inside `#if XR_D3D12` and dead in R6. Section 5.
9. Preprocessor directive lines: `USE_DX11` 390, `XR_NATIVE` 107, `XR_VULKAN` 105, `XR_D3D12` 134, `USE_OGL` 177, `USE_DX9` 22, `XR_D3D11` 0.
10. Outside the counts: the engine (`xrEngine`, `xrCore`), HLSL shaders, `xrD3D12` itself.

## Method

- File set: `xrRenderPC_R4/sources.cmake` (one flat list, no nested include), filtered as `xrRenderPC_R6/CMakeLists.txt` does; headers followed through `#include` inside the five render directories.
- Text: comments removed; `#if` chains evaluated with `USE_DX11`, `XR_VULKAN`, `XR_NATIVE` defined, `RENDER` = `R_R4`, `USE_DX9`, `USE_OGL`, `XR_D3D12`, `XR_D3D11` undefined; a condition with any other identifier counts as active. Mention and call counts use active text only; section 7 counts the directives themselves.
- Interface mentions: `ID3D11*`, `ID3D10*`, `IDXGI*`, `ID3DBlob`, `ID3DInclude` and the `ID3D*` aliases. Enum/struct mentions: `D3D11_*`, `D3D10_*`, `DXGI_*`, `D3D_*`, `D3DX11_*`, `D3DCOMPILE_*`. Other: HRESULT, ComPtr, `_com_ptr`, `HW.pDevice`, `HW.get_context`, `HW.pContext`, `DirectX::`, `D3DX*`, `D3DCompile*`, `WIC*`.
- Method calls: `->Name(` or `.Name(` for the method names of the D3D11 device, context, resource, view, query, swap chain, factory, blob and IUnknown interfaces. Ambiguous names (`Begin`, `End`, `Draw`, `Dispatch`, `Flush`, `Present`, `GetBuffer`) count only on receivers that name a context or swap chain. The receiver type is not known to the script, so a count may differ by a few sites from a compiler-based one. `Create` counts device and factory `Create*` calls; `Ctx` counts the context calls listed in the task.

## 1. Sources compiled into `xrRender_R6`

| Directory | Listed files | Lines | Files with DirectX mentions (incl. reached headers) |
|---|---|---|---|
| `xrRender` | 179 | 74,321 | 56 |
| `xrRender_R2` | 30 | 12,694 | 6 |
| `xrRenderPC_R4` | 60 | 26,516 | 54 |
| `xrRenderDX11` | 30 | 12,717 | 37 |
| `xrRenderPC_R6` | 2 | 103 | 0 |
| total | 301 | 126,351 | 153 |

Reached headers outside the list: 196 files, 33,879 lines. R6 own files: `CMakeLists.txt` 81 lines, `stdafx.h` 13 lines (includes `xrRenderPC_R4/stdafx.h`, which includes `D3D9.h`, `D3D11.h`, `D3DCompiler.h`, `d3d11_2/3.h`, `dxgi1_4/5.h`, `TracyD3D11.hpp`), `xrRender_R6.cpp` 90 lines.

R6 definitions: `XRRENDER_R6_EXPORTS`, `RENDER_NAMESPACE=render_r6`, `USE_DX11`, `XR_VULKAN`, `XR_NATIVE`. Link list: xrCore, xrCDB, xrEngine, xrMaterialSystem, xrParticles, xrScriptEngine, xrAPI, xrMiscMath, DirectXMath, DirectXTex, NvAPI, AGS, FidelityFX API, XeSS, Streamline, xrVulkan, xrD3D12, d3dcompiler, dxguid, dwmapi, gdi32, DirectStorageHeaders.

Not compiled into R6 (every file of the five directories that is neither listed nor reached by `#include`):

- `xrRender`: 26 sources, 15 headers, 0 other.
  - sources: ResourceManager_Scripting.cpp, SH_Texture.cpp, Texture.cpp, blenders/BlenderDefault.cpp, blenders/Blender_Blur.cpp, blenders/Blender_BmmD.cpp, blenders/Blender_LaEmB.cpp, blenders/Blender_Model.cpp, blenders/Blender_Model_EbB.cpp, blenders/Blender_Particle.cpp, blenders/Blender_Screen_GRAY.cpp, blenders/Blender_Shadow_Texture.cpp, blenders/Blender_Shadow_World.cpp, blenders/Blender_Vertex.cpp, blenders/Blender_Vertex_aref.cpp, blenders/Blender_default_aref.cpp, blenders/Blender_detail_still.cpp, blenders/Blender_tree.cpp, blenders/blender_light.cpp, blenders/blender_light_direct_cascade.cpp, blenders/blender_light_point.cpp, blenders/glMSAABlender.cpp, blenders/glMinMaxSMBlender.cpp, blenders/glRainBlender.cpp, light_gi.cpp, light_smapvis.cpp
  - headers: KinematicsAddBoneTransform.hpp, blenders/BlenderDefault.h, blenders/Blender_Blur.h, blenders/Blender_LaEmB.h, blenders/Blender_Model.h, blenders/Blender_Screen_GRAY.h, blenders/Blender_Shadow_Texture.h, blenders/Blender_Shadow_World.h, blenders/Blender_Vertex.h, blenders/Blender_Vertex_aref.h, blenders/Blender_default_aref.h, blenders/blender_light.h, blenders/blender_light_direct_cascade.h, light_smapvis.h, submit_fifo.h
- `xrRender_R2`: 1 sources, 1 headers, 0 other.
  - sources: r3_rendertarget_accum_point.cpp
  - headers: r2_rendertarget_wallmarks.h
- `xrRenderPC_R4`: 1 sources, 2 headers, 2 other.
  - sources: xrRender_R4.cpp
  - headers: R_Backend_LOD.h, da_ffx_loader.h
  - other: CMakeLists.txt, sources.cmake
- `xrRenderDX11`: 0 sources, 0 headers, 0 other.
- `xrRenderPC_R6`: 0 sources, 0 headers, 1 other.
  - other: CMakeLists.txt

## 2. Files that mention DirectX

`Iface` interface-type mentions; `Enum` `D3D11_`/`DXGI_`/`D3D_` enum or struct mentions; `Other` HRESULT/ComPtr/`HW.pDevice`/DirectXTex...; `Create` device and factory `Create*` calls; `Ctx` context calls; `VK` `xrvk::` uses; `Branches` directive lines naming `USE_DX11` (D11), `USE_DX9` (D9), `USE_OGL` (GL), `XR_NATIVE` (NAT), `XR_VULKAN` (VK), `XR_D3D12` (D12). `H` marks a header reached by `#include` and not in the list. Sorted by Iface+Enum+Other.

| Path | Lines | Iface | Enum | Other | Create | Ctx | VK | Branches |
|---|---|---|---|---|---|---|---|---|
| `xrRenderDX11/CommonTypes.h` H | 303 | 54 | 358 | 0 | 0 | 0 | 0 | NAT 2 |
| `xrRender/DetailManager_MS.cpp` | 1913 | 43 | 100 | 12 | 11 | 29 | 1 | NAT 2 VK 6 |
| `xrRenderDX11/dx11StateUtils.cpp` | 634 | 0 | 149 | 0 | 0 | 0 | 0 | D11 4 |
| `xrRenderPC_R4/da_gpu_trees.cpp` | 2068 | 60 | 72 | 11 | 6 | 16 | 0 | NAT 17 |
| `xrRender/da_trees_bake.cpp` | 2104 | 43 | 32 | 35 | 9 | 14 | 0 |  |
| `xrRenderDX11/dx11HW.cpp` | 1531 | 17 | 77 | 15 | 6 | 5 | 19 | D12 14 VK 14 NAT 10 |
| `xrRender/dxImGuiRender.cpp` | 549 | 34 | 63 | 6 | 12 | 62 | 0 | VK 8 D11 7 GL 7 |
| `xrRenderDX11/dx11SH_Texture.cpp` | 814 | 20 | 58 | 20 | 12 | 6 | 0 |  |
| `xrRenderDX11/dx11R_Backend_Runtime.h` H | 1010 | 24 | 35 | 37 | 2 | 32 | 0 | D11 9 NAT 3 |
| `xrRender/da_grass_blades.cpp` | 2976 | 23 | 51 | 13 | 9 | 14 | 0 | NAT 2 |
| `xrRenderDX11/dx11r_screenshot.cpp` | 578 | 13 | 16 | 37 | 3 | 11 | 0 |  |
| `xrRender/da_snow.cpp` | 1661 | 3 | 60 | 2 | 2 | 0 | 0 |  |
| `xrRender/da_ground.cpp` | 1361 | 15 | 38 | 6 | 5 | 3 | 0 |  |
| `xrRenderPC_R4/da_rt_device.cpp` | 619 | 13 | 35 | 10 | 8 | 12 | 4 | D12 9 VK 5 |
| `xrRenderDX11/dx11BufferUtils.cpp` | 471 | 7 | 38 | 11 | 1 | 4 | 0 |  |
| `xrRenderPC_R4/r4_rendertarget_phase_cloud_map.cpp` | 192 | 1 | 10 | 41 | 1 | 3 | 0 |  |
| `xrRender/R_Backend.h` H | 723 | 42 | 4 | 4 | 0 | 4 | 0 | D11 25 GL 13 NAT 2 |
| `xrRender/da_veg.cpp` | 2780 | 13 | 27 | 9 | 4 | 23 | 0 |  |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp` | 352 | 7 | 29 | 12 | 7 | 0 | 0 |  |
| `xrRenderDX11/dx11SH_RT.cpp` | 409 | 1 | 39 | 7 | 7 | 1 | 0 | D11 3 |
| `xrRenderDX11/dx11Texture.cpp` | 455 | 8 | 14 | 25 | 3 | 0 | 0 |  |
| `xrRenderPC_R4/da_rt_passes.cpp` | 1191 | 44 | 0 | 2 | 0 | 2 | 0 |  |
| `xrRender/ShaderResourceTraits.h` H | 787 | 12 | 16 | 16 | 6 | 0 | 0 | GL 14 D11 17 D9 2 |
| `xrRenderPC_R4/r4_rendertarget_phase_vrs.cpp` | 544 | 20 | 16 | 6 | 2 | 7 | 0 | NAT 11 |
| `xrRender/da_clusters.cpp` | 1439 | 15 | 19 | 7 | 3 | 12 | 0 | NAT 2 |
| `xrRenderPC_R4/da_async.cpp` | 785 | 16 | 17 | 8 | 4 | 8 | 0 | D12 11 |
| `xrRender/da_snow_gpu.h` | 290 | 11 | 22 | 6 | 4 | 3 | 0 |  |
| `xrRender/D3DXRenderBase.cpp` | 574 | 0 | 0 | 38 | 0 | 0 | 0 | D11 5 |
| `xrRenderPC_R4/r4_shaders.cpp` | 867 | 5 | 15 | 13 | 0 | 0 | 0 | NAT 7 VK 4 D12 2 |
| `xrRenderDX11/dx11r_constants.cpp` | 374 | 8 | 21 | 1 | 0 | 0 | 0 |  |
| `xrRenderDX11/3DFluid/dx113DFluidManager.cpp` | 1010 | 7 | 20 | 2 | 2 | 0 | 0 |  |
| `xrRenderDX11/dx11HW.h` H | 189 | 12 | 12 | 4 | 0 | 0 | 0 |  |
| `xrRender/QueryHelper.h` H | 108 | 10 | 3 | 14 | 1 | 3 | 0 | D11 2 GL 2 |
| `xrRenderDX11/dx11StateUtils.h` H | 39 | 0 | 27 | 0 | 0 | 0 | 0 |  |
| `xrRenderDX11/dx11TextureUtils.cpp` | 145 | 0 | 27 | 0 | 0 | 0 | 0 |  |
| `xrRender/tss_def.cpp` | 524 | 0 | 26 | 0 | 0 | 0 | 0 | D11 4 GL 2 D9 1 |
| `xrRender/stats_manager.cpp` | 252 | 6 | 19 | 0 | 0 | 0 | 0 | D11 7 |
| `xrRenderDX11/StateManager/dx11StateCache.cpp` | 146 | 12 | 9 | 3 | 3 | 0 | 0 |  |
| `xrRenderDX11/dx11GpuTimers.cpp` | 320 | 0 | 12 | 12 | 4 | 10 | 0 |  |
| `xrRenderPC_R4/da_rt_native.cpp` | 559 | 11 | 0 | 13 | 0 | 0 | 40 | D12 31 |
| `xrRenderDX11/StateManager/dx11SamplerStateCache.cpp` | 315 | 7 | 9 | 7 | 1 | 6 | 0 |  |
| `xrRenderPC_R4/r4_water_field.cpp` | 297 | 4 | 15 | 3 | 3 | 0 | 0 |  |
| `xrRender/da_hzb.cpp` | 228 | 7 | 7 | 7 | 5 | 3 | 0 | NAT 1 |
| `xrRender/R_Backend_Runtime.cpp` | 706 | 9 | 4 | 7 | 0 | 2 | 0 | D11 25 NAT 7 D9 1 GL 9 |
| `xrRenderPC_R4/da_rt_scene.cpp` | 2393 | 19 | 0 | 1 | 0 | 0 | 0 |  |
| `xrRenderPC_R4/da_light_volumes.cpp` | 419 | 6 | 9 | 3 | 2 | 5 | 0 |  |
| `xrRender/da_ui_picture.cpp` | 139 | 4 | 10 | 3 | 2 | 6 | 0 |  |
| `xrRenderPC_R4/da_dxc.cpp` | 993 | 4 | 12 | 1 | 0 | 0 | 15 | NAT 2 VK 14 |
| `xrRenderPC_R4/da_framegen_fsr_vk.cpp` | 549 | 2 | 6 | 9 | 0 | 0 | 25 | VK 1 |
| `xrRenderPC_R4/r2_test_hw.cpp` | 487 | 7 | 5 | 5 | 0 | 0 | 1 | D12 2 VK 2 |
| `xrRender/SH_Texture.h` H | 265 | 14 | 2 | 0 | 0 | 0 | 0 | D11 12 GL 4 |
| `xrRenderPC_R4/r4_rendertarget_phase_water_ripple.cpp` | 573 | 6 | 5 | 5 | 1 | 7 | 0 |  |

Table totals (52 files): Iface 719, Enum 1670, Other 509, Create 151, Ctx 313.

Files with fewer than 16 mentions (name, total) (101): `xrRender/BufferUtils.h` (15), `xrRenderDX11/3DFluid/dx113DFluidData.cpp` (15), `xrRenderDX11/3DFluid/dx113DFluidRenderer.cpp` (14), `xrRenderDX11/dx11Native.h` (14), `xrRenderPC_R4/r4_rendertarget_phase_froxels.cpp` (14), `xrRenderPC_R4/da_rt_device.h` (13), `xrRenderPC_R4/r4_rendertarget.h` (13), `xrRender/da_fire.cpp` (12), `xrRender/da_menu_frame.cpp` (12), `xrRenderDX11/StateManager/dx11ShaderResourceStateCache.h` (12), `xrRenderDX11/dx11ConstantBuffer.cpp` (12), `xrRenderDX11/dx11HWCaps.cpp` (12), `xrRender/SH_Atomic.h` (11), `xrRenderDX11/3DFluid/dx113DFluidData.h` (11), `xrRenderPC_R4/da_upscaler_dlss.cpp` (11), `xrRenderPC_R4/r4_rendertarget_phase_visor_drops.cpp` (11), `xrRenderDX11/StateManager/dx11StateManager.cpp` (10), `xrRenderPC_R4/da_upscaler_xess.cpp` (10), `xrRender_R2/r2.cpp` (10), `xrRender/r__sync_point.cpp` (9), `xrRender/xr_effgamma.cpp` (9), `xrRenderDX11/StateManager/dx11StateManager.h` (9), `xrRender/ResourceManager.h` (8), `xrRender/da_autolod.cpp` (7), `xrRender/stats_manager.h` (7), `xrRenderDX11/StateManager/dx11ShaderResourceStateCache.cpp` (7), `xrRender/SH_RT.h` (6), `xrRender/Shader.h` (6), `xrRender/tss_def.h` (6), `xrRenderDX11/StateManager/dx11State.cpp` (6), `xrRenderDX11/StateManager/dx11StateCache.h` (6), `xrRenderDX11/dx11ResourceManager_Resources.cpp` (6), `xrRenderPC_R4/da_upscaler_fsr_vk.cpp` (6), `xrRenderPC_R4/r4_rendertarget_phase_combine.cpp` (6), `xrRenderPC_R4/r4_rendertarget_phase_gtao.cpp` (6), `xrRenderPC_R4/r4_rendertarget_u_set_rt.cpp` (6), `xrRender_R2/r2.h` (6), `xrRenderDX11/3DFluid/dx113DFluidManager.h` (5), `xrRenderDX11/StateManager/dx11SamplerStateCache.h` (5), `xrRenderDX11/dx11ConstantBuffer.h` (5), `xrRenderPC_R4/da_async.h` (5), `xrRenderPC_R4/da_framegen.cpp` (5), `xrRenderPC_R4/da_upscaler.h` (5), `xrRender_R2/r2_R_lights.cpp` (5), `xrRender/R_DStreams.h` (4), `xrRender/ResourceManager_Resources.cpp` (4), `xrRender/Shader.cpp` (4), `xrRender/da_ground.h` (4), `xrRender/r__dsgraph_render.cpp` (4), `xrRenderDX11/StateManager/dx11State.h` (4), `xrRenderDX11/dx11GpuTimers.h` (4), `xrRenderPC_R4/da_streamline.cpp` (4), `xrRenderPC_R4/r4_rendertarget_phase_upscale.cpp` (4), `xrRender/ResourceManager.cpp` (3), `xrRender/da_veg_internal.h` (3), `xrRender/r__occlusion.cpp` (3), `xrRenderPC_R4/da_dxc.h` (3), `xrRenderPC_R4/da_framegen.h` (3), `xrRenderPC_R4/r4_rendertarget_phase_smaa.cpp` (3), `xrRender_R2/r2_R_render.cpp` (3), `xrRender/ColorMapManager.cpp` (2), `xrRender/D3DXRenderBase.h` (2), `xrRender/R_Backend_Runtime.h` (2), `xrRender/blenders/dx11RainBlender.cpp` (2), `xrRender/da_trees.cpp` (2), `xrRender/r_constants.h` (2), `xrRender/xrRender_console.cpp` (2), `xrRender/xr_effgamma.h` (2), `xrRenderDX11/Blender_Recorder_R3.cpp` (2), `xrRenderDX11/dx11TextureUtils.h` (2), `xrRenderPC_R4/da_ffx_vk.cpp` (2), `xrRenderPC_R4/r4_rendertarget_phase_clouds.cpp` (2), `xrRenderPC_R4/r4_rendertarget_phase_hdao.cpp` (2), `xrRenderPC_R4/r4_rendertarget_phase_taa.cpp` (2), `xrRenderPC_R4/stdafx.h` (2), `xrRender_R2/r2_rendertarget_phase_smap_S.cpp` (2), `xrRender/Blender_Recorder.cpp` (1), `xrRender/Blender_Recorder_R2.cpp` (1), `xrRender/R_Backend.cpp` (1), `xrRender/SH_Atomic.cpp` (1), `xrRender/da_fire.h` (1), `xrRender/da_veg.h` (1), `xrRender/dxEnvironmentRender.cpp` (1), `xrRender/r__dsgraph_structure.h` (1), `xrRender/r__occlusion.h` (1), `xrRenderPC_R4/da_dstorage.cpp` (1), `xrRenderPC_R4/da_dstorage.h` (1), `xrRenderPC_R4/da_native_caps.cpp` (1), `xrRenderPC_R4/da_native_caps.h` (1), `xrRenderPC_R4/da_rt.h` (1), `xrRenderPC_R4/da_streamline.h` (1), `xrRenderPC_R4/da_streamline_sl.h` (1), `xrRenderPC_R4/da_upscaler.cpp` (1), `xrRenderPC_R4/da_vrs.cpp` (1), `xrRenderPC_R4/da_vrs.h` (1), `xrRenderPC_R4/r4_rendertarget_phase_da_bloom.cpp` (1), `xrRenderPC_R4/r4_rendertarget_phase_da_mblur.cpp` (1), `xrRenderPC_R4/r4_rendertarget_phase_hud_shadow.cpp` (1), `xrRenderPC_R4/r4_rendertarget_phase_sky_water_velocity.cpp` (1), `xrRenderPC_R4/r4_rendertarget_phase_ssr.cpp` (1), `xrRender_R2/r2_rendertarget_phase_accumulator.cpp` (1).

Compiled or reached files without any DirectX mention: 344 of 497.

## 3. API surface

### 3.1 Methods called, by interface

| Interface | Distinct methods | Call sites |
|---|---|---|
| ID3D11Device | 23 | 162 |
| ID3D11DeviceContext | 75 | 424 |
| Resource / View / DeviceChild / reflection | 4 | 68 |
| IDXGISwapChain | 7 | 13 |
| IDXGIFactory / IDXGIAdapter | 4 | 10 |
| ID3D11Device / IDXGIFactory5 | 1 | 5 |
| ID3DBlob | 2 | 23 |
| IUnknown | 3 | 129 |
| ID3D11InfoQueue | 2 | 3 |
| total | 121 | 837 |

#### ID3D11Device

| Method | Call sites | Files |
|---|---|---|
| `CreateTexture2D` | 46 | 24 |
| `CreateBuffer` | 27 | 13 |
| `CreateShaderResourceView` | 26 | 12 |
| `CreateUnorderedAccessView` | 12 | 11 |
| `CreateQuery` | 7 | 4 |
| `CreateTexture3D` | 7 | 6 |

Fewer than 7 call sites (method n): `CreateRenderTargetView` 5, `CreateSamplerState` 4, `CheckFormatSupport` 3, `CreateDepthStencilView` 3, `CreateInputLayout` 3, `CreateBlendState` 2, `CreateComputeShader` 2, `CreateDepthStencilState` 2, `CreatePixelShader` 2, `CreateRasterizerState` 2, `CreateTexture1D` 2, `CreateVertexShader` 2, `CreateDeferredContext` 1, `CreateDomainShader` 1, `CreateGeometryShader` 1, `CreateHullShader` 1, `GetDeviceRemovedReason` 1.

#### ID3D11DeviceContext

| Method | Call sites | Files |
|---|---|---|
| `Map` | 86 | 32 |
| `Unmap` | 84 | 32 |
| `CSSetUnorderedAccessViews` | 38 | 14 |
| `CopyResource` | 31 | 20 |
| `UpdateSubresource` | 22 | 8 |
| `CopySubresourceRegion` | 12 | 6 |
| `End` | 7 | 4 |
| `GetData` | 7 | 4 |

Fewer than 7 call sites (method n): `OMSetRenderTargets` 6, `ClearUnorderedAccessViewUint` 5, `PSSetSamplers` 5, `PSSetShaderResources` 5, `FinishCommandList` 4, `IASetVertexBuffers` 4, `RSSetScissorRects` 4, `Begin` 3, `DSSetShader` 3, `ExecuteCommandList` 3, `GSSetShader` 3, `HSSetShader` 3, `IASetIndexBuffer` 3, `IASetInputLayout` 3, `IASetPrimitiveTopology` 3, `OMSetBlendState` 3, `OMSetDepthStencilState` 3, `PSSetShader` 3, `RSSetState` 3, `RSSetViewports` 3, `VSSetConstantBuffers` 3, `VSSetShader` 3, `VSSetShaderResources` 3, `CSSetConstantBuffers` 2, `CSSetSamplers` 2, `CSSetShader` 2, `CSSetShaderResources` 2, `ClearDepthStencilView` 2, `ClearRenderTargetView` 2, `ClearState` 2, `ClearUnorderedAccessViewFloat` 2, `ClearView` 2, `Dispatch` 2, `DrawIndexed` 2, `ResolveSubresource` 2, `DSGetShader` 1, `DSSetConstantBuffers` 1, `DSSetSamplers` 1, `DSSetShaderResources` 1, `DispatchIndirect` 1, `Draw` 1, `DrawIndexedInstanced` 1, `Flush` 1, `GSGetShader` 1, `GSSetConstantBuffers` 1, `GSSetSamplers` 1, `GSSetShaderResources` 1, `HSGetShader` 1, `HSSetConstantBuffers` 1, `HSSetSamplers` 1, `HSSetShaderResources` 1, `IAGetIndexBuffer` 1, `IAGetInputLayout` 1, `IAGetPrimitiveTopology` 1, `IAGetVertexBuffers` 1, `OMGetBlendState` 1, `OMGetDepthStencilState` 1, `PSGetSamplers` 1, `PSGetShader` 1, `PSGetShaderResources` 1, `PSSetConstantBuffers` 1, `RSGetScissorRects` 1, `RSGetState` 1, `RSGetViewports` 1, `VSGetConstantBuffers` 1, `VSGetShader` 1, `VSSetSamplers` 1.

#### Resource / View / DeviceChild / reflection

| Method | Call sites | Files |
|---|---|---|
| `GetDesc` | 49 | 22 |
| `GetType` | 7 | 3 |

Fewer than 7 call sites (method n): `GetResource` 6, `SetPrivateData` 6.

#### IDXGISwapChain

| Method | Call sites | Files |
|---|---|---|

Fewer than 7 call sites (method n): `SetFullscreenState` 4, `GetBuffer` 2, `GetFullscreenState` 2, `Present` 2, `GetContainingOutput` 1, `ResizeBuffers` 1, `ResizeTarget` 1.

#### IDXGIFactory / IDXGIAdapter

| Method | Call sites | Files |
|---|---|---|

Fewer than 7 call sites (method n): `GetDesc1` 5, `EnumAdapters1` 3, `CreateSwapChain` 1, `GetParent` 1.

#### ID3D11Device / IDXGIFactory5

| Method | Call sites | Files |
|---|---|---|

Fewer than 7 call sites (method n): `CheckFeatureSupport` 5.

#### ID3DBlob

| Method | Call sites | Files |
|---|---|---|
| `GetBufferSize` | 12 | 5 |
| `GetBufferPointer` | 11 | 5 |

#### IUnknown

| Method | Call sites | Files |
|---|---|---|
| `Release` | 88 | 36 |
| `AddRef` | 30 | 12 |
| `QueryInterface` | 11 | 5 |

#### ID3D11InfoQueue

| Method | Call sites | Files |
|---|---|---|

Fewer than 7 call sites (method n): `GetMessage` 2, `GetNumStoredMessages` 1.

Methods of the device and context interfaces with no call site in the compiled render code: `CSGetConstantBuffers`, `CSGetSamplers`, `CSGetShader`, `CSGetShaderResources`, `CSGetUnorderedAccessViews`, `CheckCounter`, `CheckCounterInfo`, `CheckMultisampleQualityLevels`, `CopyStructureCount`, `CreateClassLinkage`, `CreateCounter`, `CreateGeometryShaderWithStreamOutput`, `CreatePredicate`, `DSGetConstantBuffers`, `DSGetSamplers`, `DSGetShaderResources`, `DiscardResource`, `DiscardView`, `DrawAuto`, `DrawIndexedInstancedIndirect`, `DrawInstanced`, `DrawInstancedIndirect`, `GSGetConstantBuffers`, `GSGetSamplers`, `GSGetShaderResources`, `GenerateMips`, `GetCreationFlags`, `GetFeatureLevel`, `GetImmediateContext`, `GetPredication`, `GetResourceMinLOD`, `HSGetConstantBuffers`, `HSGetSamplers`, `HSGetShaderResources`, `OMGetRenderTargets`, `OMGetRenderTargetsAndUnorderedAccessViews`, `OMSetRenderTargetsAndUnorderedAccessViews`, `OpenSharedResource`, `PSGetConstantBuffers`, `SOGetTargets`, `SOSetTargets`, `SetExceptionMode`, `SetPredication`, `SetResourceMinLOD`, `VSGetSamplers`, `VSGetShaderResources`.

### 3.2 Interface types

Aliases are folded into the type they name (`ID3DBuffer` -> `ID3D11Buffer`). `ID3D12ShaderReflection*` is what `ID3DShaderReflection*` resolves to in R6.

| Interface | Mentions | Files |
|---|---|---|
| `ID3D11Buffer` | 157 | 35 |
| `ID3D11ShaderResourceView` | 152 | 24 |
| `ID3D11Texture2D` | 116 | 35 |
| `ID3D11UnorderedAccessView` | 71 | 18 |
| `ID3D11DeviceContext` | 69 | 24 |
| `ID3D11Resource` | 57 | 29 |
| `ID3D11DepthStencilView` | 50 | 25 |
| `ID3D11RenderTargetView` | 38 | 13 |
| `ID3D11Query` | 23 | 6 |
| `ID3D11Texture3D` | 20 | 8 |
| `ID3D11SamplerState` | 14 | 4 |
| `ID3D11Device` | 13 | 10 |
| `ID3DBlob` | 13 | 9 |
| `ID3D11CommandList` | 12 | 6 |
| `ID3D11BlendState` | 11 | 6 |
| `ID3D11DepthStencilState` | 11 | 6 |
| `ID3D11RasterizerState` | 11 | 6 |

Fewer than 10 mentions: `ID3D12ShaderReflection` 8, `ID3D11InputLayout` 7, `ID3D11PixelShader` 7, `ID3D11VertexShader` 7, `ID3D12ShaderReflectionConstantBuffer` 7, `ID3D11ClassLinkage` 6, `ID3D11ComputeShader` 6, `ID3D11DomainShader` 6, `ID3D11GeometryShader` 6, `ID3D11HullShader` 6, `IDXGIFactory1` 6, `IDXGIAdapter1` 5, `ID3D11Texture1D` 4, `ID3DInclude` 3, `IDXGIDevice` 3, `ID3D11Device3` 2, `ID3D11DeviceContext1` 2, `ID3D11InfoQueue` 2, `ID3D11View` 2, `ID3D12ShaderReflectionType` 2, `ID3D12ShaderReflectionVariable` 2, `IDXGIFactory2` 2, `IDXGIFactory5` 2, `IDXGISwapChain2` 2, `IDXGIOutput` 1, `IDXGISwapChain` 1, `IDXGISwapChain1` 1.

### 3.3 Structs and enum types

38 struct types and 19 enum types, with the number of uses (aliases folded in).

Struct types (uses): `D3D11_TEXTURE2D_DESC` 53, `D3D11_BUFFER_DESC` 34, `D3D11_SUBRESOURCE_DATA` 32, `D3D11_MAPPED_SUBRESOURCE` 29, `D3D11_BOX` 22, `D3D11_SAMPLER_DESC` 20, `D3D11_RASTERIZER_DESC` 19, `D3D11_BLEND_DESC` 18, `D3D11_DEPTH_STENCIL_DESC` 18, `D3D11_SHADER_RESOURCE_VIEW_DESC` 14, `D3D11_TEXTURE3D_DESC` 13, `D3D11_VIEWPORT` 11, `D3D_SHADER_MACRO` 11, `D3D11_INPUT_ELEMENT_DESC` 8, `D3D11_QUERY_DESC` 6, `D3D11_UNORDERED_ACCESS_VIEW_DESC` 6, `D3D12_SHADER_TYPE_DESC` 6, `DXGI_ADAPTER_DESC1` 5, `D3D11_RECT` 4, `D3D11_RENDER_TARGET_VIEW_DESC` 4, `DXGI_SWAP_CHAIN_DESC` 4, `D3D11_DEPTH_STENCIL_VIEW_DESC` 3, `D3D11_TEXTURE1D_DESC` 3, `D3D12_SHADER_BUFFER_DESC` 3, `D3D12_SHADER_DESC` 2, `D3D12_SHADER_INPUT_BIND_DESC` 2, `D3D12_SHADER_VARIABLE_DESC` 2, `D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS` 1, `D3D11_FEATURE_DATA_D3D11_OPTIONS` 1, `D3D11_FEATURE_DATA_DOUBLES` 1, `D3D11_FEATURE_DATA_THREADING` 1, `D3D11_QUERY_DATA_PIPELINE_STATISTICS` 1, `D3D11_QUERY_DATA_TIMESTAMP_DISJOINT` 1, `D3D11_RENDER_TARGET_BLEND_DESC` 1, `D3D12_SIGNATURE_PARAMETER_DESC` 1, `DXGI_MODE_DESC` 1, `DXGI_SWAP_CHAIN_DESC1` 1, `DXGI_SWAP_CHAIN_FULLSCREEN_DESC` 1.

Enum types (uses): `DXGI_FORMAT` 42, `D3D11_FILTER` 12, `D3D_PRIMITIVE_TOPOLOGY` 10, `D3D11_COMPARISON_FUNC` 6, `D3D11_RESOURCE_DIMENSION` 5, `D3D11_USAGE` 5, `D3D11_CULL_MODE` 3, `D3D11_FILL_MODE` 3, `D3D11_FORMAT_SUPPORT` 3, `D3D11_STENCIL_OP` 3, `D3D11_TEXTURE_ADDRESS_MODE` 3, `D3D11_BLEND` 2, `D3D11_BLEND_OP` 2, `D3D11_BIND_FLAG` 1, `D3D11_MAP` 1, `D3D11_QUERY` 1, `D3D_CBUFFER_TYPE` 1, `D3D_DRIVER_TYPE` 1, `D3D_FEATURE_LEVEL` 1.

### 3.4 Enumerators and constants, by family

| Family | Names | Uses | Members (uses) |
|---|---|---|---|
| `D3D11_BIND_*` | 7 | 115 | SHADER_RESOURCE 64, UNORDERED_ACCESS 25, RENDER_TARGET 8, INDEX_BUFFER 6, VERTEX_BUFFER 6, CONSTANT_BUFFER 3, DEPTH_STENCIL 3 |
| `D3D11_USAGE_*` | 4 | 99 | DEFAULT 46, IMMUTABLE 26, STAGING 19, DYNAMIC 8 |
| `D3D11_BLEND_*` | 22 | 64 | OP_ADD 8, ONE 7, INV_SRC_ALPHA 5, ZERO 5, SRC_ALPHA 4, DEST_ALPHA 3, DEST_COLOR 3, INV_DEST_ALPHA 3, INV_DEST_COLOR 3, INV_SRC1_COLOR 3, INV_SRC_COLOR 3, SRC1_COLOR 3, SRC_COLOR 3, INV_SRC1_ALPHA 2, SRC1_ALPHA 2, BLEND_FACTOR 1, INV_BLEND_FACTOR 1, OP_MAX 1, OP_MIN 1, OP_REV_SUBTRACT 1, ... (+2 more) |
| `D3D11_MAP_*` | 4 | 41 | READ 22, WRITE_DISCARD 11, FLAG_DO_NOT_WAIT 5, WRITE_NO_OVERWRITE 3 |
| `D3D_FEATURE_*` | 6 | 40 | LEVEL_11_0 13, LEVEL_10_1 8, LEVEL_10_0 7, LEVEL_11_1 4, LEVEL_12_0 4, LEVEL_12_1 4 |
| `D3D11_CPU_*` | 2 | 27 | ACCESS_READ 18, ACCESS_WRITE 9 |
| `D3D11_RESOURCE_*` | 7 | 26 | MISC_BUFFER_ALLOW_RAW_VIEWS 8, DIMENSION_TEXTURE2D 5, MISC_DRAWINDIRECT_ARGS 5, MISC_BUFFER_STRUCTURED 3, MISC_TEXTURECUBE 3, DIMENSION_TEXTURE1D 1, DIMENSION_TEXTURE3D 1 |
| `D3D11_COMPARISON_*` | 8 | 25 | ALWAYS 9, NEVER 6, LESS 3, LESS_EQUAL 3, EQUAL 1, GREATER 1, GREATER_EQUAL 1, NOT_EQUAL 1 |
| `D3D11_STENCIL_*` | 8 | 22 | OP_KEEP 15, OP_DECR 1, OP_DECR_SAT 1, OP_INCR 1, OP_INCR_SAT 1, OP_INVERT 1, OP_REPLACE 1, OP_ZERO 1 |
| `D3D11_COMMONSHADER_*` | 1 | 19 | SAMPLER_SLOT_COUNT 19 |
| `D3D11_TEXTURE_*` | 5 | 17 | ADDRESS_CLAMP 9, ADDRESS_BORDER 4, ADDRESS_WRAP 2, ADDRESS_MIRROR 1, ADDRESS_MIRROR_ONCE 1 |
| `D3D11_SRV_*` | 3 | 12 | DIMENSION_BUFFEREX 7, DIMENSION_BUFFER 3, DIMENSION_TEXTURE2D 2 |
| `D3D_SIT_*` | 10 | 12 | SAMPLER 2, UAV_RWTYPED 2, CBUFFER 1, TEXTURE 1, UAV_APPEND_STRUCTURED 1, UAV_CONSUME_STRUCTURED 1, UAV_FEEDBACKTEXTURE 1, UAV_RWBYTEADDRESS 1, UAV_RWSTRUCTURED 1, UAV_RWSTRUCTURED_WITH_COUNTER 1 |
| `DXGI_SWAP_*` | 5 | 12 | CHAIN_FLAG_ALLOW_MODE_SWITCH 3, CHAIN_FLAG_ALLOW_TEARING 3, EFFECT_DISCARD 3, EFFECT_FLIP_DISCARD 2, EFFECT_FLIP_SEQUENTIAL 1 |
| `DXGI_ERROR_*` | 6 | 10 | DEVICE_REMOVED 3, DEVICE_RESET 3, DEVICE_HUNG 1, DRIVER_INTERNAL_ERROR 1, INVALID_CALL 1, NOT_FOUND 1 |
| `D3D_PRIMITIVE_*` | 6 | 9 | TOPOLOGY_UNDEFINED 4, TOPOLOGY_LINELIST 1, TOPOLOGY_LINESTRIP 1, TOPOLOGY_POINTLIST 1, TOPOLOGY_TRIANGLELIST 1, TOPOLOGY_TRIANGLESTRIP 1 |
| `D3D11_FILTER_*` | 5 | 9 | MIN_MAG_MIP_LINEAR 3, ANISOTROPIC 2, MIN_MAG_MIP_POINT 2, COMPARISON_ANISOTROPIC 1, COMPARISON_MIN_MAG_LINEAR_MIP_POINT 1 |
| `D3D11_DSV_*` | 4 | 8 | DIMENSION_TEXTURE2D 3, DIMENSION_TEXTURE2DARRAY 3, DIMENSION_TEXTURE2DMS 1, DIMENSION_TEXTURE2DMSARRAY 1 |
| `D3D11_PRIMITIVE_*` | 3 | 8 | TOPOLOGY_TRIANGLELIST 4, TOPOLOGY_3_CONTROL_POINT_PATCHLIST 3, TOPOLOGY 1 |
| `D3D11_QUERY_*` | 5 | 8 | EVENT 3, OCCLUSION 2, PIPELINE_STATISTICS 1, TIMESTAMP 1, TIMESTAMP_DISJOINT 1 |
| `D3D11_BUFFEREX_*` | 1 | 7 | SRV_FLAG_RAW 7 |
| `D3D11_UAV_*` | 3 | 7 | DIMENSION_BUFFER 4, DIMENSION_TEXTURE2D 2, DIMENSION_TEXTURE2DARRAY 1 |
| `D3D11_FILL_*` | 2 | 7 | SOLID 5, WIREFRAME 2 |
| `D3D11_ASYNC_*` | 1 | 7 | GETDATA_DONOTFLUSH 7 |
| `D3D_SRV_*` | 6 | 7 | DIMENSION_TEXTURE3D 2, DIMENSION_TEXTURE2D 1, DIMENSION_TEXTURE2DARRAY 1, DIMENSION_TEXTURE2DMS 1, DIMENSION_TEXTURE2DMSARRAY 1, DIMENSION_TEXTURECUBE 1 |
| `D3D11_FORMAT_*` | 5 | 7 | SUPPORT_DEPTH_STENCIL 2, SUPPORT_DISPLAY 2, SUPPORT_RENDER_TARGET 1, SUPPORT_TEXTURE2D 1, SUPPORT_TYPED_UNORDERED_ACCESS_VIEW 1 |
| `DXGI_GAMMA_*` | 2 | 6 | CONTROL 3, CONTROL_CAPABILITIES 3 |
| `D3D11_COLOR_*` | 1 | 6 | WRITE_ENABLE_ALL 6 |

Smaller families (names, uses): `D3D11_CULL_*` 3, 6; `D3D_SVC_*` 6, 6; `D3D11_RTV_*` 3, 5; `D3D11_DEPTH_*` 2, 5; `D3D11_INPUT_*` 2, 5; `D3D11_BUFFER_*` 1, 4; `D3D11_FEATURE_*` 4, 4; `D3DCOMPILE_ENABLE_*` 1, 4; `D3D11_VIEWPORT_*` 1, 4; `D3D11_CLEAR_*` 2, 3; `D3D11_REQ_*` 1, 3; `D3D_SVT_*` 3, 3; `D3D_OK_*` 1, 2; `D3DCOMPILE_PACK_*` 1, 2; `DXGI_RGB_*` 1, 2; `D3D_CT_*` 2, 2; `D3D_DRIVER_*` 2, 2; `DXGI_USAGE_*` 1, 2; `DXGI_PRESENT_*` 2, 2; `DXGI_STATUS_*` 1, 2; `D3D_DEBUG_*` 1, 1; `D3D_NAME_*` 1, 1; `D3D10_INCLUDE_*` 1, 1; `D3DCOMPILE_OPTIMIZATION_*` 1, 1; `D3DCOMPILE_DEBUG_*` 1, 1; `D3D11_FLOAT32_*` 1, 1; `D3D11_STANDARD_*` 1, 1; `D3D11_MESSAGE_*` 1, 1; `DXGI_SCALING_*` 1, 1; `DXGI_FEATURE_*` 1, 1.

### 3.5 `DXGI_FORMAT_*` values

55 distinct values, 278 uses; the bare type `DXGI_FORMAT` is named 42 times. Picture formats come from DDS headers through DirectXTex, so most block-compressed formats are not named in the sources.

| Format | Uses | Format | Uses | Format | Uses |
|---|---|---|---|---|---|
| `R32_UINT` | 34 | `R8G8B8A8_UNORM` | 29 | `R8_UNORM` | 21 |
| `R16G16B16A16_FLOAT` | 17 | `R32_TYPELESS` | 16 | `R16_UNORM` | 13 |
| `R32G32B32A32_FLOAT` | 13 | `UNKNOWN` | 12 | `R16G16_FLOAT` | 10 |
| `R32_FLOAT` | 9 | `R16_FLOAT` | 7 | `D24_UNORM_S8_UINT` | 6 |
| `R24G8_TYPELESS` | 6 | `R32G8X24_TYPELESS` | 6 | `R8G8_UNORM` | 6 |
| `D32_FLOAT_S8X24_UINT` | 5 | `R32G32_FLOAT` | 5 | `D16_UNORM` | 4 |
| `D32_FLOAT` | 4 | `R16_TYPELESS` | 4 | `R8G8B8A8_UNORM_SRGB` | 4 |
| `B8G8R8A8_UNORM` | 3 | `B8G8R8X8_UNORM` | 3 | `R16G16B16A16_UNORM` | 3 |
| `R8G8B8A8_SNORM` | 3 | `B8G8R8A8_UNORM_SRGB` | 2 | `R10G10B10A2_UNORM` | 2 |
| `R16G16_SNORM` | 2 | `R16G16_UNORM` | 2 | `R16_UINT` | 2 |

One use: `A8_UNORM`, `B8G8R8A8_TYPELESS`, `BC1_UNORM`, `R10G10B10A2_TYPELESS`, `R16G16B16A16_SINT`, `R16G16B16A16_SNORM`, `R16G16B16A16_TYPELESS`, `R16G16_SINT`, `R16_SINT`, `R24_UNORM_X8_TYPELESS`, `R32G32B32A32_SINT`, `R32G32B32A32_TYPELESS`, `R32G32B32A32_UINT`, `R32G32B32_FLOAT`, `R32G32B32_SINT`, `R32G32B32_TYPELESS`, `R32_FLOAT_X8X24_TYPELESS`, `R8G8B8A8_TYPELESS`, `R8G8B8A8_UINT`, `R8G8_SNORM`, `R8G8_TYPELESS`, `R8_TYPELESS`, `R8_UINT`, `X24_TYPELESS_G8_UINT`, `X32_TYPELESS_G8X24_UINT`.

## 4. Native escape hatches (`xrRenderVK/vk_api.h`, 430 lines, namespace `xrvk`)

| Function | Purpose | `xrvk::` sites | `xrnative::` wrapper sites |
|---|---|---|---|
| `CreateDevice` | Creates the Vulkan device behind ID3D11Device and the immediate context (feature level 11_1). | 1 |  |
| `CreateSwapChainForHwnd` | Swap chain of a window behind IDXGISwapChain1. | 2 |  |
| `SetSwapChainProvider` | Re-makes the chain through an SDK provider (AMD FSR frame generation). | 1 |  |
| `SubmitToQueue` | Submits an SDK VkSubmitInfo array under the layer queue lock. | 2 |  |
| `NativeQueue` | The VkQueue behind a Queue enum value. | 2 |  |
| `SetAdaptiveVsync` | Switches vsync presents to FIFO_RELAXED. | 1 |  |
| `SetNextPresentId` | Id of the next present (VkPresentIdKHR) for latency markers. | 1 |  |
| `SetSubmitThread` | Enables the thread that submits and presents. | 1 |  |
| `SetPresentMarker` | Callback around the real present, on its thread. | 1 |  |
| `ProbeAdapter` | Tests whether an adapter can run the Vulkan renderer. | 1 |  |
| `IsLayerDevice` | True for objects created by this library. | 0 |  |
| `SavePipelineCache` | Saves the pipeline cache now. | 1 |  |
| `PrewarmPipelines` | Builds pipelines from the journals in the background. | 1 |  |
| `GetNativeCaps` | Capability structure of the device (NativeCaps). | 3 |  |
| `DrawIndexedIndirectCount` | vkCmdDrawIndexedIndirectCount over D3D11 buffers. | 1 | 1 |
| `DrawInstancedIndirectCount` | vkCmdDrawIndirectCount over D3D11 buffers. | 1 |  |
| `DispatchMesh` | Mesh draw with the bound mesh, task and pixel shaders. | 1 | 1 |
| `SetShadingRate` | Per-draw shading rate and rate image (D3D12 values). | 1 | 1 |
| `BeginUavOverlap` | Suppresses barriers between non-overlapping UAV runs. | 0 |  |
| `EndUavOverlap` | Restores D3D11 serialization. | 0 |  |
| `UavBarrier` | Global UAV barrier inside an overlap run. | 2 | 4 |
| `WaitQuery` | Blocks until the GPU passed a query End, with timeout. | 1 |  |
| `QueryVideoMemory` | Budget and usage of local video memory. | 2 | 1 |
| `PersistentData` | Persistently mapped bytes of a staging upload buffer. | 1 |  |
| `AllocateBindless` | Reserves a range of the bindless descriptor set 7. | 1 |  |
| `WriteBindless` | Writes a 2D texture SRV into a bindless slot. | 1 |  |
| `WriteBindlessBuffer` | Writes a buffer as a raw buffer into a bindless slot. | 2 |  |
| `FreeBindless` | Releases bindless slots after the frames in flight. | 1 |  |
| `SetComputePushConstants` | Push constants of following dispatches (up to 64 bytes). | 1 |  |
| `SaveComputeSection` | Saves compute shader, SRVs, UAVs, CB0, samplers and targets. | 1 |  |
| `RestoreComputeSection` | Restores what SaveComputeSection kept. | 1 |  |
| `CreateRtBuffer` | Device-local buffer with device address for the RT lane. | 2 |  |
| `BufferAddress` | Device address of a buffer. | 2 |  |
| `AllocateUpload` | Frame upload memory with a device address. | 1 |  |
| `RequireRead` | Moves textures into the shader-read state for bindless reads. | 1 |  |
| `TextureWriteGeneration` | Counter that grows when texture contents may change. | 1 |  |
| `AccelBuildSizes` | Build sizes of a bottom- or top-level acceleration structure. | 1 |  |
| `CreateAccel` | Creates an acceleration structure. | 1 |  |
| `ReleaseAccel` | Releases an acceleration structure after the GPU finished. | 1 |  |
| `AccelAddress` | Device address of an acceleration structure. | 1 |  |
| `CreateAccelView` | SRV that binds an acceleration structure. | 1 |  |
| `BuildAccel` | Records an acceleration structure build. | 1 |  |
| `CopyAccelCompact` | Records a compacting copy. | 1 |  |
| `AccelBarrier` | Orders every write before every later access. | 3 |  |
| `CreateAccelSizeQuery` | Query object for compacted sizes. | 1 |  |
| `WriteCompactedSizes` | Records compacted-size writes. | 1 |  |
| `ReadCompactedSizes` | Reads compacted sizes after the work completed. | 1 |  |
| `ReleaseAccelSizeQuery` | Frees the size query. | 1 |  |
| `GetNativeDevice` | VkInstance, VkPhysicalDevice, VkDevice and queue indices. | 6 |  |
| `PrepareNativeImage` | Puts a texture into a compute layout and describes the VkImage. | 14 |  |
| `BeginNative` | The immediate VkCommandBuffer, rendering closed, barriers recorded. | 4 |  |
| `EndNative` | The layer binds its state again. | 4 |  |
| `ParseShaderContainer` | Parses the GRZV container (DXIL, SPIR-V, bindings). | 3 |  |
| `BuildShaderContainer` | Writes the GRZV container. | 1 |  |
| `SpirvCompileArgs` | DXC arguments for the SPIR-V compile. | 2 |  |
| `Flush` | Submits the immediate context, optionally waits for GPU idle. | 6 |  |

56 functions, 11 structs, 3 classes and 4 enums are declared; functions without a direct `xrvk::` site: `IsLayerDevice`, `BeginUavOverlap`, `EndUavOverlap`.

`xrvk::` mentions by file (162 in total): `xrRenderPC_R4/da_rt_native.cpp` 40, `xrRenderPC_R4/da_framegen_fsr_vk.cpp` 25, `xrRenderDX11/dx11HW.cpp` 19, `xrRenderPC_R4/da_dxc.cpp` 15, `xrRenderPC_R4/da_upscaler_xess.cpp` 12, `xrRenderPC_R4/da_upscaler_fsr_vk.cpp` 12, `xrRenderDX11/dx11Native.h` 12, `xrRenderPC_R4/da_streamline.cpp` 6, `xrRenderPC_R4/da_upscaler_dlss.cpp` 5, `xrRenderPC_R4/da_rt_device.cpp` 4, `xrRenderPC_R4/da_ffx_vk.cpp` 2, `xrRenderPC_R4/da_native_caps.cpp` 2, `xrRenderPC_R4/da_streamline.h` 2, `xrRenderPC_R4/da_framegen.h` 1, `xrRenderPC_R4/r2_test_hw.cpp` 1, `xrRender/r__sync_point.cpp` 1, `xrRenderPC_R4/da_framegen.cpp` 1, `xrRenderPC_R4/da_streamline_sl.h` 1, `xrRender/DetailManager_MS.cpp` 1.

Related calls that are not in `vk_api.h`: `xrnative::GetCaps`, `Reflect` and `ShaderBytecode` in `dx11Native.h` open the GRZV container so that constant tables are reflected from its DXIL part; `xrd3d12::` is called from `da_dxc.cpp` and `r4_shaders.cpp` for DXC compilation (`ShaderCompile`, `CompileShader`, `CompileSpirv`, `Reflect`, `Disassemble`, `IsDxil`, `LoadShaderCompiler`; 29 sites).

## 5. External DirectX-family dependencies

CMake link of R6: `DirectXMath`, `DirectXTex`, `xrVulkan`, `xrD3D12`, `d3dcompiler`, `dxguid`, `dwmapi`, `gdi32`, `Microsoft::DirectStorageHeaders`, vendor SDKs. `xrVulkan` links `dxguid` and `dxgi` publicly and needs the Windows SDK headers `d3d11.h`, `d3d11_1.h`, `dxgi1_6.h`.

| Dependency | Sites | Files | Main files (sites) | Use |
|---|---|---|---|---|
| DirectXTex (DirectX:: texture API) | 69 | 5 | `da_trees_bake.cpp` 17, `dx11Texture.cpp` 16, `r4_rendertarget_phase_cloud_map.cpp` 16 | DDS and picture load, mip generation, compression, capture, save |
| DirectXMath (XM*, DirectX::XM) | 287 | 11 | `render_phase_sun_old.cpp` 103, `r2_R_sun_support.h` 73, `dx113DFluidRenderer.cpp` 36 | header-only SIMD math: sun, fluid, skinning, vegetation |
| DirectXMesh | 0 | 0 |  | not used |
| d3dcompiler (FXC: D3DCompile/Reflect/Disassemble/Blob) | 35 | 12 | `r4_shaders.cpp` 8, `dx11HW.cpp` 7, `dx11HW.h` 4 | FXC compile path, blob type, include handler, shader macros |
| dxcompiler (DXC: IDxc*/dxcapi) | 0 | 0 |  | no direct use; DXC is reached through `xrd3d12::` |
| DXIL reflection / xrd3d12:: service | 49 | 5 | `da_dxc.cpp` 33, `CommonTypes.h` 12, `dx11Native.h` 2 | DXC compile and DXIL/DXBC reflection of constant tables |
| dxguid / IID & __uuidof | 25 | 10 | `dx11HW.cpp` 9, `r2_test_hw.cpp` 3, `CommonTypes.h` 2 | IID_* and __uuidof for QueryInterface |
| dxgi (IDXGI*, CreateDXGIFactory) | 399 | 46 | `dx11HW.cpp` 64, `DetailManager_MS.cpp` 52, `da_snow.cpp` 51 | adapters, factory, swap chain; DXGI_FORMAT is counted here |
| d3d11 (D3D11CreateDevice, d3d11*.h) | 4 | 3 | `stdafx.h` 2, `DetailManager_MS.cpp` 1, `dx11HW.cpp` 1 | device-creation path and headers |
| D3D12 (ID3D12*, D3D12_*, d3d12.h) | 23 | 2 | `da_vrs.cpp` 20, `r2_test_hw.cpp` 3 | `D3D12_SHADING_RATE_*` constants in `da_vrs.cpp`; test code |
| D3D9 types (D3DVERTEXELEMENT9, D3DFORMAT, D3DDECL*, ...) | 837 | 95 | `FSkinnedTypes.h` 134, `r2_rendertarget.cpp` 69, `D3DUtils.cpp` 48 | vertex declaration vocabulary of the shared render code |
| WIC (wincodec, IWIC*, WIC_*) | 13 | 3 | `r4_rendertarget_phase_cloud_map.cpp` 6, `dx11r_screenshot.cpp` 5, `da_trees_bake.cpp` 2 | screenshot encode, picture load |
| DirectStorage (dstorage.h, IDStorage*) | 0 | 0 |  | none active in R6: `da_dstorage.cpp` is inside `#if XR_D3D12` |
| COM helpers (HRESULT, ComPtr, wrl, comdef) | 296 | 50 | `dx11HW.cpp` 28, `dx11r_screenshot.cpp` 23, `r4_shaders.cpp` 21 | HRESULT checks; SUCCEEDED and FAILED included |
| NVAPI (NvAPI_*) | 12 | 2 | `dx11HWCaps.cpp` 8, `da_streamline.cpp` 4 | vendor caps, Streamline helper |
| AMD AGS (ags*) | 0 | 0 |  | linked, no active use |
| AMD FidelityFX (ffx*) | 125 | 4 | `da_framegen_fsr_vk.cpp` 80, `da_upscaler_fsr_vk.cpp` 36, `da_ffx_vk.cpp` 6 | FSR upscale and frame generation, Vulkan path |
| Intel XeSS (xess*) | 65 | 4 | `da_upscaler_xess.cpp` 30, `da_xess.cpp` 17, `da_xess.h` 16 | XeSS upscaler, Vulkan path |
| NVIDIA Streamline (sl::, sl*.h) | 193 | 3 | `da_streamline.cpp` 134, `da_upscaler_dlss.cpp` 53, `da_streamline_sl.h` 6 | DLSS, Reflex, frame generation |
| NVIDIA NGX / DLSS (nvsdk_ngx) | 0 | 0 |  | no direct use (through Streamline) |
| dwmapi (Dwm*) | 7 | 1 | `dx11HW.cpp` 7 | DWM queries in the HW class |
| gdi32 / user32 display (GetDeviceCaps, EnumDisplay*) | 4 | 2 | `present_pacing.h` 3, `dx11HW.cpp` 1 | refresh-rate and monitor queries |
| Vulkan (vulkan headers / vk*) | 136 | 10 | `da_framegen_fsr_vk.cpp` 72, `da_upscaler_fsr_vk.cpp` 16, `da_streamline.cpp` 14 | SDK glue on native handles (not the layer) |
| DXGI debug / d3d11 SDK layers (InfoQueue) | 4 | 1 | `dx11HW.cpp` 4 | debug message queue |

Notes:
- D3D9 row: the shared render code still uses the D3D9 vertex-declaration vocabulary (`D3DVERTEXELEMENT9`, `D3DDECL*`, `D3DFORMAT`, `D3DCOLOR`) and `D3D9.h` is included by `stdafx.h`; the layer does not provide it.
- DirectXTex is called in: `da_trees_bake.cpp`, `r4_rendertarget_build_textures.cpp`, `dx11Texture.cpp`, `r4_rendertarget_phase_cloud_map.cpp`, `dx11r_screenshot.cpp`.
- `r4_shaders.cpp` implements `ID3DInclude` (`includer`) in render code. `da_framegen_fsr.cpp` holds a proxy implementation of `IDXGIFactory2` (`fsr_capture_factory`), but it lies in a branch that is inactive in R6 (R6 uses `da_framegen_fsr_vk.cpp`).

### Layer (`xrRenderVK`) dependencies

| Item | Count in layer sources (comments removed) |
|---|---|
| interface-type mentions (ID3D11*, IDXGI*, annotation) | 909 |
| `D3D11_*` / `DXGI_*` / `D3D_*` names | 1110 |
| HRESULT / E_* / S_OK / DXGI_ERROR_* | 581 |
| IID_* / __uuidof | 26 |
| Vulkan entry calls (`vk*(`) | 330 |

Includes of the layer: `<d3d11.h>`, `<d3d11_1.h>`, `<dxgi1_6.h>`, `<windows.h>`, `<vulkan/vulkan.h>` (Vulkan loaded at run time through `vk_loader`), `<immintrin.h>`, the C++ standard library, `../xrRender/present_pacing.h`, `../xrRender/submit_fifo.h`. No DirectXTex, DirectXMath, d3dcompiler, DXC or WIC. Libraries: `dxguid` and `dxgi` (PUBLIC).

| Layer file | Lines |
|---|---|
| `vk_device.cpp` | 2706 |
| `vk_infra.cpp` | 2579 |
| `vk_context_ops.cpp` | 2529 |
| `vk_layer.h` | 2168 |
| `vk_context_state.cpp` | 2118 |
| `vk_objects.cpp` | 1934 |
| `vk_front.cpp` | 1030 |
| `vk_pipeline.cpp` | 1030 |
| `vk_swapchain.cpp` | 978 |
| `vk_prewarm.cpp` | 787 |
| `vk_spirv.cpp` | 758 |
| `vk_raytracing.cpp` | 642 |
| `vk_api.h` | 430 |
| `vk_stream.h` | 373 |
| `vk_native.cpp` | 339 |
| `vk_stream.cpp` | 332 |
| `vk_loader.h` | 241 |
| `vk_loader.cpp` | 88 |
| total | 21,062 |

## 6. Classes of `vk_layer.h`

Span = lines of the declaration in `vk_layer.h`. Impl = lines of out-of-line member definitions (bodies, by brace matching) per `.cpp`. Classes without an interface are internal helpers.

| Class or struct | D3D11/DXGI interface | Span | Impl lines (file) |
|---|---|---|---|
| `Timeline` |  | 21 | 73 (vk_infra.cpp) |
| `DeferredReleaser` |  | 18 | 39 (vk_infra.cpp) |
| `MemoryAllocator` |  | 40 | 413 (vk_infra.cpp) |
| `UploadPagePool` |  | 19 | 101 (vk_infra.cpp) |
| `UploadAllocator` |  | 12 | 37 (vk_infra.cpp) |
| `InitUploader` |  | 41 | 353 (vk_infra.cpp) |
| `LayoutCache` |  | 19 | 200 (vk_infra.cpp) |
| `DescriptorAllocator` |  | 30 | 144 (vk_infra.cpp) |
| `NullResources` |  | 15 | 115 (vk_infra.cpp) |
| `QueryPoolSet` |  | 24 | 62 (vk_infra.cpp) |
| `PrivateData` |  | 18 | 113 (vk_objects.cpp) |
| `DynamicHeap` |  | 45 | 210 (vk_infra.cpp) |
| `Resource` |  | 77 | 15 (vk_objects.cpp) |
| `Buffer` | ID3D11Buffer | 16 | 143 (vk_objects.cpp) |
| `Texture1D` | ID3D11Texture1D | 15 | 28 (vk_objects.cpp) |
| `Texture2D` | ID3D11Texture2D | 19 | 62 (vk_objects.cpp) |
| `Texture3D` | ID3D11Texture3D | 15 | 28 (vk_objects.cpp) |
| `View` |  | 47 | 90 (vk_objects.cpp) |
| `ShaderResourceView` | ID3D11ShaderResourceView | 12 | 196 (vk_objects.cpp) |
| `RenderTargetView` | ID3D11RenderTargetView | 12 | 123 (vk_objects.cpp) |
| `DepthStencilView` | ID3D11DepthStencilView | 12 | 108 (vk_objects.cpp) |
| `UnorderedAccessView` | ID3D11UnorderedAccessView | 13 | 156 (vk_objects.cpp) |
| `BlendState` | ID3D11BlendState | 10 | header only |
| `DepthStencilState` | ID3D11DepthStencilState | 11 | header only |
| `RasterizerState` | ID3D11RasterizerState | 12 | header only |
| `SamplerState` | ID3D11SamplerState | 12 | 8 (vk_device.cpp) |
| `Shader` |  | 20 | 34 (vk_objects.cpp) |
| `ShaderObject` |  | 17 | 6 (vk_objects.cpp) |
| `InputLayout` | ID3D11InputLayout | 23 | header only |
| `GraphicsPipelineDesc` |  | 25 | 25 (vk_pipeline.cpp) |
| `PipelineCache` |  | 56 | 645 (vk_pipeline.cpp), 380 (vk_prewarm.cpp) |
| `Query` | ID3D11Query | 28 | 67 (vk_objects.cpp) |
| `CommandList` | ID3D11CommandList | 28 | 18 (vk_objects.cpp) |
| `StateTracker` |  | 28 | 147 (vk_context_ops.cpp) |
| `Context` | ID3D11DeviceContext | 379 | 1375 (vk_context_ops.cpp), 1435 (vk_context_state.cpp) |
| `Device` | ID3D11Device | 229 | 44 (vk_context_ops.cpp), 1752 (vk_device.cpp), 61 (vk_raytracing.cpp) |
| `SwapChain` | IDXGISwapChain1 | 104 | 772 (vk_swapchain.cpp) |

Header-only structs and classes without an interface (name, span): `FormatInfo` 8, `SubmitJob` 31, `Allocation` 10, `UploadPage` 9, `UploadAlloc` 7, `SetBinding` 10, `SetLayout` 8, `PipelineLayout` 7, `DeviceChild` 34, `ImageState` 8, `SubRange` 5, `DynamicVersion` 6, `ShaderInterface` 26, `ShaderRef` 7, `StageBindings` 15, `ImageUpload` 7, `ContextRef` 6.

Classes outside `vk_layer.h` that implement a D3D11/DXGI interface: `FrontContext` (`ID3D11DeviceContext`; declared in `vk_stream.h`, implemented in `vk_front.cpp`, 1,030 lines; the immediate context the engine holds while the recording thread runs), `Device::DxgiDevice` (`IDXGIDevice`, `vk_device.cpp`), `Context::Annotation` and `FrontContext::Annotation` (`ID3DUserDefinedAnnotation`, `vk_context_ops.cpp`, `vk_front.cpp`).

`vk_layer.h` has 250 lines with `STDMETHOD` or `override`. IDXGIFactory and IDXGIAdapter are the system objects, handed in by the engine.

## 7. Preprocessor inventory

Directive lines (`#if`, `#ifdef`, `#ifndef`, `#elif`) that name the macro, in compiled and reached files, by directory.

| Macro | `xrRender` | `xrRender_R2` | `xrRenderPC_R4` | `xrRenderDX11` | `xrRenderPC_R6` | Total | Defined in R6 |
|---|---|---|---|---|---|---|---|
| `USE_DX11` | 269 | 95 | 0 | 26 | 0 | 390 | yes |
| `USE_DX9` | 20 | 2 | 0 | 0 | 0 | 22 | no |
| `USE_OGL` | 126 | 51 | 0 | 0 | 0 | 177 | no |
| `XR_NATIVE` | 27 | 9 | 53 | 18 | 0 | 107 | yes |
| `XR_VULKAN` | 16 | 2 | 70 | 17 | 0 | 105 | yes |
| `XR_D3D12` | 0 | 1 | 111 | 22 | 0 | 134 | no |
| `XR_D3D11` | 0 | 0 | 0 | 0 | 0 | 0 | no |

Other switches on `#if` lines of these files:

| Macro | Directive lines |
|---|---|
| `RENDER` | 353 |
| `R_R1` | 63 |
| `R_R2` | 50 |
| `R_R3` | 23 |
| `R_R4` | 225 |
| `R_GL` | 39 |
| `DA_RT_LANE` | 50 |
| `HAS_DX11_2` | 3 |
| `HAS_DX11_3` | 8 |
| `HAS_DXGI1_4` | 1 |
| `HAS_DXGI1_5` | 4 |
| `USE_RENDERDOC` | 6 |
| `USE_D3DX` | 1 |
| `_EDITOR` | 110 |
| `MASTER_GOLD` | 38 |
| `DEBUG` | 129 |
| `_DEBUG` | 8 |

Lines dropped by comment stripping and inactive branches: 16,008 of 160,230 (an upper bound of API-dead code; it includes comment lines).

Files with the most API-switch directives:

| File | D11 | D9 | GL | NAT | VK | D12 |
|---|---|---|---|---|---|---|
| `xrRender/R_Backend_Runtime.cpp` | 25 | 1 | 9 | 7 | 0 | 0 |
| `xrRender/R_Backend.h` | 25 | 0 | 13 | 2 | 0 | 0 |
| `xrRenderDX11/dx11HW.cpp` | 0 | 0 | 0 | 10 | 14 | 14 |
| `xrRender/ShaderResourceTraits.h` | 17 | 2 | 14 | 0 | 0 | 0 |
| `xrRenderPC_R4/da_rt_native.cpp` | 0 | 0 | 0 | 0 | 0 | 31 |
| `xrRender_R2/r2.cpp` | 21 | 0 | 6 | 1 | 0 | 0 |
| `xrRender_R2/r2_R_render.cpp` | 17 | 0 | 4 | 4 | 0 | 0 |
| `xrRender/SH_Atomic.h` | 15 | 0 | 9 | 0 | 0 | 0 |

