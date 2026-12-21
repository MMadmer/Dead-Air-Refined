# Vulkan-native renderer: inventory of the DirectX surface of `xrRender_R6`

A record. The inventory of the sources compiled into `xrRender_R6.dll` and of the `xrvk` layer, taken on 2026-12-08
for the decision to give the Vulkan renderer a source tree without DirectX types (`ARCHITECTURE.md`, `PLAN.md`).
Every tree, library and interface it counts is gone: the renderer is built from `src/Layers/Vulkan` over `gvk`, and
the DirectX renderers and their shared tree were removed in 1.7.0. The counts came from scripts over comment-stripped,
preprocessed text; the per-file, per-method and per-format tables are in the history of the repository.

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
