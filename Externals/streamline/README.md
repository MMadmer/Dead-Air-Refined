# NVIDIA Streamline 2.14.16 (vendored subset)

DLSS Super Resolution and DLAA (D3D11 and D3D12), DLSS Frame Generation (D3D12 and Vulkan) and Reflex
for the Dead Air: Refined renderers. Plain vendor drop, not a submodule; nothing here is modified.

| | |
| --- | --- |
| Version | 2.14.16 (`include/sl_version.h`), tag `v2.14.16`, released 2026-10-16 |
| Source | https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip |
| Archive | 276,016,170 bytes, SHA-256 `32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b` (checked after download) |
| Licences | Streamline: MIT (`license.txt`, `3rd-party-licenses.md`). `nvngx_dlss.dll`, `nvngx_dlssg.dll`: NVIDIA RTX SDKs licence (`bin/x64/nvngx_dlss.license.txt`). Reflex: `bin/x64/reflex.license.txt`. |

## What was taken

- `include/`: all 24 public headers of the archive, unchanged.
- `lib/x64/sl.interposer.lib`: import library of the interposer (65,176 bytes).
- `bin/x64/`: the **production** binaries only (never `bin/x64/development/`, which draw a watermark).
  Every file carries a valid Authenticode signature of NVIDIA Corporation (checked).

| File | Bytes | File version | SHA-256 |
| --- | ---: | --- | --- |
| `sl.interposer.dll` | 652,928 | 2.14.16.0 | `b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf` |
| `sl.common.dll` | 843,904 | 2.14.16.0 | `38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75` |
| `sl.pcl.dll` | 360,064 | 2.14.16.0 | `5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770` |
| `sl.reflex.dll` | 388,736 | 2.14.16.0 | `443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122` |
| `sl.dlss.dll` | 422,016 | 2.14.16.0 | `18871eea87c90345da97d8109faa81ea7d5840e8d99b51b55b0e46cfa177f84e` |
| `sl.dlss_g.dll` | 637,056 | 2.14.16.0 | `3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f` |
| `nvngx_dlss.dll` | 58,956,912 | 310.9.16.0 | `d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e` |
| `nvngx_dlssg.dll` | 7,506,544 | 310.9.16.0 | `8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7` |

Together 69,768,160 bytes (66.5 MiB) added to the game package.

- Licence files: `license.txt` (MIT), `3rd-party-licenses.md`, `bin/x64/nvngx_dlss.license.txt`,
  `bin/x64/reflex.license.txt`.

Left out on purpose: `bin/x64/development/*`, the plugins the game does not use (`sl.nis`, `sl.dlss_d`,
`sl.deepdvc`, `sl.directsr`, `sl.nvperf` - the latter under the Nsight Perf SDK licence),
`NvLowLatencyVk.dll` (Vulkan only), `nvngx_dlssd.dll`, `nvngx_deepdvc.dll`, sources, symbols, docs,
`scripts/*.json` (development configuration, ignored by production DLLs).

## Build and runtime use

CMake (`cmake/XRay.Dependencies.cmake`):

- `NVIDIA::StreamlineHeaders`: include directory plus `wintrust`/`crypt32` for `sl_security.h`. For a
  module that loads `sl.interposer.dll` itself (`LoadLibraryW` + `GetProcAddress("slInit")` ...).
- `NVIDIA::Streamline`: the above plus `sl.interposer.lib` linked with `/DELAYLOAD:sl.interposer.dll`
  (and `delayimp`). The module loads without the DLL; the first `sl*` call binds the delay-load. The
  `sl_*.h` helper functions (`slDLSSGetOptimalSettings`, `slDLSSGSetOptions`, ...) need
  `slGetFeatureFunction` at link time, so this is the target a renderer normally links.
- `xray_stage_windows_runtime` copies the eight DLLs above next to `xrEngine.exe`, and
  `packaging/dead-air-x64/installer/runtime-files.txt` lists them.

Rules for the integration (checked with the in-game `tools/qa/water/upscaler_tour.lua` on an RTX 3070 Laptop GPU,
driver 616.92):

1. Verify, then load by absolute path, before the first `sl*` call:
   `sl::security::verifyEmbeddedSignature(<exe dir>\sl.interposer.dll)`, then
   `LoadLibraryExW(<exe dir>\sl.interposer.dll)`. The delay-load helper then binds to that module.
   The interposer verifies every plugin it loads itself.
2. `sl_security.h` defines functions and globals (not `inline`): include it in exactly one
   translation unit per module, otherwise the link fails with LNK2005. It also prints its verdict
   with `printf`.
3. `slInit` runs early, never inside `DllMain`. Manual hooking (`eUseManualHooking`), plugin path =
   the exe directory, `pathToLogsAndData = nullptr` (no log file). In the test it took about 2-5 s
   (NGX probing of the DLSS-G minimum spec), so it belongs off the critical path of the first frame.
   The default flags also enable OTA updates (`eAllowOTA | eLoadDownloadedPlugins`), which NVIDIA
   recommends keeping; the test switched them off.
4. Result on that GPU: `slIsFeatureSupported` DLSS = ok, Reflex = ok, PCL = ok,
   DLSS-G = `eErrorNoSupportedAdapterFound` (RTX 40 or newer is required, plus HAGS);
   `slGetFeatureRequirements` flags DLSS 0x7 (D3D11 | D3D12 | Vulkan), DLSS-G 0x16 (D3D12 | Vulkan |
   hardware scheduling required).
5. `slShutdown` before the device and swap chain are released.

## Updating

Download the new release zip from the URL pattern above, check its size and SHA-256 against the
GitHub release, replace the files listed here from `include/`, `lib/x64/` and the production
`bin/x64/` (never `development/`), check every DLL's NVIDIA signature, run the in-game check `tools/qa/water/upscaler_tour.lua`, update
this file and the Streamline entry in `docs/dead-air/DEPENDENCIES.md`. Never re-sign or modify the DLLs: NGX refuses a
DLL whose NVIDIA signature is broken.
