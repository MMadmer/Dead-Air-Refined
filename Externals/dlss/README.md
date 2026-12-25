# NVIDIA DLSS 310.9.16 for Linux (NGX, vendored subset)

DLSS Super Resolution and DLAA for the Vulkan renderer of the Linux build. Windows reaches the same DLSS through
Streamline (`Externals/streamline/README.md`), which NVIDIA does not make for Linux; here NGX is called directly. Plain
vendor drop, not a submodule; nothing here is modified.

| | |
| --- | --- |
| Version | DLSS 310.9.16, tag `v310.9.16` of https://github.com/NVIDIA/DLSS: the version of the Windows DLL |
| Source | `https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/<path>`, each file checked against the git blob hash of the tag's tree (GitHub API) |
| Licence | `LICENSE.txt` (NVIDIA RTX SDKs licence): the library goes out with the program unmodified, its notice in `ThirdPartyLicenses.txt` |

## What was taken

| Here | SDK path | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| `LICENSE.txt` | `LICENSE.txt` | 26,620 | `d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0` |
| `bin/linux-x64/libnvidia-ngx-dlss.so.310.9.16` | `lib/Linux_x86_64/rel/` | 59,481,944 | `30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6` |
| `lib/linux-x64/libnvsdk_ngx.a` | `lib/Linux_x86_64/` | 89,002 | `d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df` |
| `include/nvsdk_ngx.h` | `include/` | 40,289 | `dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848` |
| `include/nvsdk_ngx_defs.h` | `include/` | 44,313 | `ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e` |
| `include/nvsdk_ngx_defs_vk.h` | `include/` | 3,196 | `0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031` |
| `include/nvsdk_ngx_helpers.h` | `include/` | 5,317 | `5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471` |
| `include/nvsdk_ngx_helpers_cuda.h` | `include/` | 3,593 | `f2851a76107bdf4fbcb7b261f3c35573c312d8ecb4bc18fb02d9e2cec7705042` |
| `include/nvsdk_ngx_helpers_d3d.h` | `include/` | 31,976 | `ec75224f36ed6580baaf250fa83620405ad81a1d98c2c436654a0c9cf6a6b8ba` |
| `include/nvsdk_ngx_helpers_vk.h` | `include/` | 19,720 | `c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623` |
| `include/nvsdk_ngx_params.h` | `include/` | 7,744 | `943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc` |
| `include/nvsdk_ngx_vk.h` | `include/` | 38,382 | `2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d` |

The headers of the other interfaces are here because `nvsdk_ngx_helpers.h` includes them. Left out: the development
library (it draws a watermark), DLSS frame generation (`docs/dead-air/LINUX.md` says why), ray reconstruction, the
samples and the guides.

## Build and runtime use

- `NVIDIA::NGX` (`cmake/XRay.Dependencies.Linux.cmake`): the static library with its includes, linked into the renderer.
  It loads `libnvidia-ngx.so.1` of the driver by name when it is initialised, so the program starts without a driver of
  NVIDIA; it needs `libstdc++` and `libdl`.
- `xray_stage_runtime` copies `libnvidia-ngx-dlss.so.310.9.16` beside the program and `tools/package/release.py linux`
  takes it into the package. The name with its version is what NGX looks for: it must stay.
- The code is `Platform/Linux/da_nvidia.cpp` (what NGX asks of the instance and the device, its start, what the card can
  do) and `da_upscaler_dlss_ngx.cpp` (the upscaler) of `src/Layers/Vulkan`. Every refusal is a line of the log that
  starts with `[DLSS]`, and DLSS is then not offered.
- NGX is not safe to call from several threads: every call is under `da_streamline_serial()`.

DLSS 2.4 and newer need a driver of 22 March 2022 or later, 510.60.02 (DLSS programming guide, 9.7).

**The signature.** NGX of the driver loads a library only with NVIDIA's signature, which on Linux is the ELF section
`.nvsig`. The release library of 310.6.0 went out without it and the driver refuses it ("failed to load signed snippet",
"Unable to find correct signature ELF section"). 310.4.0, 310.5.0, 310.5.3 and this 310.9.16 have the section: check it
in every new version (`readelf -S`), and never strip or change the file.

## Updating

List the tag's tree through `https://api.github.com/repos/NVIDIA/DLSS/git/trees/<tag>?recursive=1`, download the same
paths, compare each file with the blob hash of the tree, look for `.nvsig` in the library, change its name in
`cmake/XRay.Dependencies.Linux.cmake`, take the same version for Windows (`Externals/streamline/README.md`), and update
this file and the entry in `docs/dead-air/DEPENDENCIES.md`. The library is under a folder git ignores: `git add -f`.
