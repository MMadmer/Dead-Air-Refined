# Microsoft DirectX Shader Compiler 1.10.2611 (vendored subset)

The shader compiler of the Vulkan renderer: the engine's HLSL shaders compiled to
SPIR-V, native passes (ray tracing, mesh shaders) included. Plain vendor drop, not a submodule;
nothing here is modified.

| | |
| --- | --- |
| Version | 1.10.2611 (tag `v1.10.2611`, released 2026-12-02), file version 1.10.2611.19 |
| Source | https://github.com/microsoft/DirectXShaderCompiler/releases (asset `dxc_2026_11_26.zip`, 32,522,444 bytes: https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/dxc_2026_11_26.zip) |
| Archive | SHA-256 `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113` (checked after download) |
| Licences | `dxcompiler.dll`: University of Illinois/NCSA (`LICENSE-LLVM.txt`) and MIT (`LICENCE-MIT.txt`); the distributables: Microsoft Software License Terms (`LICENSE-MS.txt`) |

## What was taken

- `bin/x64/`: the runtime DLL, with a valid Authenticode signature of Microsoft Corporation
  (checked). The release's `dxil.dll`, which signs DXIL for Direct3D 12, is not taken: SPIR-V needs
  no signature.

| File | Bytes | File version | SHA-256 |
| --- | ---: | --- | --- |
| `dxcompiler.dll` | 22,462,304 | 1.10.2611.19 | `518cca724267f5d89e1ab5610b70cdcb29311ed65bb9f20ce956f451e7245238` |

22,462,304 bytes (21.4 MiB) added to the game package.

- `bin/linux-x64/libdxcompiler.so` and `include/dxc/{dxcapi.h,WinAdapter.h}` (the interface, which the Windows SDK has on
  Windows): from the same release's `linux_dxc_2026_11_25.x86_x64.tar.gz` (13,397,882 bytes, SHA-256
  `71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005`, checked after download). The library:
  31,977,312 bytes, SHA-256 `52876ddc5f6ebbb1e7004c588c36f9751267d0833df154eefe7941576b96a637`. Used by the build for Linux
  alone.

- Licence files: `LICENSE-MS.txt`, `LICENSE-LLVM.txt`, `LICENCE-MIT.txt`, unchanged.

Left out on purpose: headers for Windows (`dxcapi.h` and `d3d12shader.h` come from the Windows SDK 10.0.26100,
whose COM interfaces match this release), import libraries (the DLLs are loaded by absolute path),
`dxc.exe`, `dxv.exe`, the x86 and arm64 builds.

## Build and runtime use

CMake (`cmake/XRay.Dependencies.cmake`): `XRAY_DXC_RUNTIME_FILES` lists the DLL;
`xray_stage_windows_runtime` copies it next to `xrEngine.exe`, and
`packaging/dead-air-x64/installer/runtime-files.txt` lists it. The renderer loads `dxcompiler.dll`
from the program's directory by its full path.

## Obligations (Microsoft Software License Terms, `LICENSE-MS.txt`)

The DLL is shipped unmodified, as part of an application that adds significant primary
functionality; distributors and end users are bound to terms at least as protective of Microsoft
(`docs/dead-air/DEPENDENCIES.md`); no Microsoft trademark is used to suggest endorsement.
