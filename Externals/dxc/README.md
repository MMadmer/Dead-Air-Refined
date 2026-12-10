# Microsoft DirectX Shader Compiler 1.10.2611 (vendored subset)

The shader compiler of the DirectX 12 renderer (`xrRender_R5.dll`): engine shaders as DXIL / Shader
Model 6, native passes (ray tracing, mesh shaders). Plain vendor drop, not a submodule; nothing here
is modified. `xrRender_R4.dll` keeps FXC (`d3dcompiler_47.dll`) and never loads these DLLs.

| | |
| --- | --- |
| Version | 1.10.2611 (tag `v1.10.2611`, released 2026-12-02), file version 1.10.2611.19 |
| Source | https://github.com/microsoft/DirectXShaderCompiler/releases (asset `dxc_2026_11_26.zip`, 32,522,444 bytes: https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/dxc_2026_11_26.zip) |
| Archive | SHA-256 `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113` (checked after download) |
| Licences | `dxcompiler.dll`: University of Illinois/NCSA (`LICENSE-LLVM.txt`) and MIT (`LICENCE-MIT.txt`); `dxil.dll` and the distributables: Microsoft Software License Terms (`LICENSE-MS.txt`) |

## What was taken

- `bin/x64/`: the two runtime DLLs. Both carry a valid Authenticode signature of Microsoft
  Corporation (checked).

| File | Bytes | File version | SHA-256 |
| --- | ---: | --- | --- |
| `dxcompiler.dll` | 22,462,304 | 1.10.2611.19 | `518cca724267f5d89e1ab5610b70cdcb29311ed65bb9f20ce956f451e7245238` |
| `dxil.dll` | 2,070,824 | 1.10.2611.19 | `5f85c590a2580c261c8969d1667b8ffeb9bd4bb4e983e067ec880ae4e7039b85` |

Together 24,533,128 bytes (23.4 MiB) added to the game package.

- Licence files: `LICENSE-MS.txt`, `LICENSE-LLVM.txt`, `LICENCE-MIT.txt`, unchanged.

Left out on purpose: headers (`dxcapi.h` and `d3d12shader.h` come from the Windows SDK 10.0.26100,
whose COM interfaces match this release), import libraries (the DLLs are loaded by absolute path),
`dxc.exe`, `dxv.exe`, the x86 and arm64 builds.

## Build and runtime use

CMake (`cmake/XRay.Dependencies.cmake`): `XRAY_DXC_RUNTIME_FILES` lists both DLLs;
`xray_stage_windows_runtime` copies them next to `xrEngine.exe`, and
`packaging/dead-air-x64/installer/runtime-files.txt` lists them. The layer loads `dxcompiler.dll`
from the executable's directory with `LoadLibraryExW` and the full path; `dxil.dll` must sit next to
it, because it signs the DXIL and the D3D12 runtime refuses unsigned shaders.

## Obligations (Microsoft Software License Terms, `LICENSE-MS.txt`)

The DLLs are shipped unmodified, as part of an application that adds significant primary
functionality; distributors and end users are bound to terms at least as protective of Microsoft
(`docs/dead-air/DEPENDENCIES.md`); no Microsoft trademark is used to suggest endorsement.
