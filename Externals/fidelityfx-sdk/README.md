# AMD FSR SDK 2.4.0 (ffx-api, vendored subset)

FSR upscaling and FSR frame generation for the Vulkan renderer. Plain vendor drop, not a submodule.

- Windows uses AMD's signed DLLs: FSR 4.1 on Radeon RX 6000 and newer and on recent Ryzen AI graphics, FSR 3.1.6 on any
  other GPU, the loader picks per adapter.
- AMD has no library for Linux. There the program holds FSR 3.1.6 and the FSR 3 frame generation built from the SDK's
  own sources (`source/`), on every GPU. FSR 4 is not among the sources: the SDK has its network in the DLL alone.

| | |
| --- | --- |
| Version | AMD FSR SDK 2.4.0, tag `v2.4.0` of https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK (upscaler 4.1.2, frame generation 4.0.2, frame generation swap chain 4.0.0; the Vulkan files) |
| Source | `https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/<path>`, each file checked against the git blob hash of the tag's tree (GitHub API) |
| Licence | `license.md` (AMD FSR SDK licence; the files taken here are all in its MIT list, the Vulkan DLLs included), `3rdpartynotice.md` |

## What was taken

| Here | SDK path | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| `bin/amd_fidelityfx_framegeneration_vk.dll` | `Kits/FidelityFX/signedbin/` | 36,806,928 | `d002dabff8c5e71eaa715fc99438cd4dc81230262a7897b16bc402efec3498b4` |
| `bin/amd_fidelityfx_loader_vk.dll` | `Kits/FidelityFX/signedbin/` | 39,184 | `38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9` |
| `bin/amd_fidelityfx_upscaler_vk.dll` | `Kits/FidelityFX/signedbin/` | 36,135,696 | `4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7` |
| `lib/amd_fidelityfx_loader_vk.lib` | `Kits/FidelityFX/signedbin/` | 2,846 | `7f0b0186c7c207779bee56f44ee6a7881b9c6ebb32038a95e8b960ccce9b3689` |
| `source/api/include/ffx_api.h` | `Kits/FidelityFX/api/include/` | 10,848 | `4d9dcf243ef5efbf03340a02f16b51a22053243a22e8a9a0b3ce91c26982b4bf` |
| `source/api/include/ffx_api.hpp` | `Kits/FidelityFX/api/include/` | 5,980 | `af441486342abfeb189c5672f3216a28446b582ad314ec4e754b81e20bb8a840` |
| `source/api/include/ffx_api_loader.h` | `Kits/FidelityFX/api/include/` | 2,977 | `18d1901dbbc881e8131b91c65ad44bb3b4a1de6c31435d5b75236f16727ba80e` |
| `source/api/include/ffx_api_matrix_helpers.h` | `Kits/FidelityFX/api/include/` | 3,343 | `f37055b1980562b75295ac0ee3f4b60dd314c8c2f21a41b7d71d9f9070858bd5` |
| `source/api/include/ffx_api_matrix_helpers.hpp` | `Kits/FidelityFX/api/include/` | 1,923 | `8f671dadf9e1267dd8a51d224e11b27656ddb9da51ef9524a177b89114548737` |
| `source/api/include/ffx_api_types.h` | `Kits/FidelityFX/api/include/` | 13,637 | `53f07c113a9ba493f297656e4481b6539aed0afc9f3cc8da682aa477d270c46c` |
| `source/api/include/vk/ffx_api_vk.h` | `Kits/FidelityFX/api/include/vk/` | 12,253 | `09ac1855bc4c2f711243d6982909385072ca3f8d30db44d1a82ee5bd637832ad` |
| `source/api/include/vk/ffx_api_vk.hpp` | `Kits/FidelityFX/api/include/vk/` | 1,866 | `7757c3ffa6b1e189bca5eec3b8c93aa8f802386642648a0dfeb8c2c52502e5ba` |
| `source/framegeneration/include/ffx_framegeneration.h` | `Kits/FidelityFX/framegeneration/include/` | 26,606 | `bc78a18aa95f5157b4699b0602700592b624788c5bc55d1762cb46a1b6557ca1` |
| `source/framegeneration/include/ffx_framegeneration.hpp` | `Kits/FidelityFX/framegeneration/include/` | 5,939 | `43854713e6e95f28a1dab783c20879f3c6cc465281ef8ad1c1a55d81c91a4a8d` |
| `source/framegeneration/include/ffx_framegeneration_api_types.h` | `Kits/FidelityFX/framegeneration/include/` | 4,976 | `396596af3df63310674e8036abd2ad0fcd061e61334e7a2c76653a2be3c686b4` |
| `source/framegeneration/include/vk/ffx_api_framegeneration_vk.h` | `Kits/FidelityFX/framegeneration/include/vk/` | 11,044 | `321d3138005757759d9ee05281d3dcd4cc2c3608bc1d524f9b1d0a6dadd49f61` |
| `source/framegeneration/include/vk/ffx_api_framegeneration_vk.hpp` | `Kits/FidelityFX/framegeneration/include/vk/` | 5,067 | `418b481f9128ed79205c602b0bb6804b3f495258d82a5b887d36db5c04bf7239` |
| `source/upscalers/include/ffx_upscale.h` | `Kits/FidelityFX/upscalers/include/` | 19,576 | `13091e7fe5fd9c82b1fb7c044b9f08f664d9653f599d2ea500738709236fca4d` |
| `source/upscalers/include/ffx_upscale.hpp` | `Kits/FidelityFX/upscalers/include/` | 4,580 | `52066379fd629080ed5c9a2821627cd7a3b972e6592565c7f3fa54a95404bac0` |
| `license.md` | `Kits/FidelityFX/docs/license.md` | 65,770 | `32357259b965d6a8001e9e508ba60eda6034027c5923a7d226ffbaff813c2bfb` |
| `3rdpartynotice.md` | `3rdpartynotice.md` | 2,519 | `3b69b1a1011622557a81b55a9a211dd797d01b8160924a5ec51b4c3432d33a4f` |

The three DLLs carry a valid Authenticode signature of Advanced Micro Devices (checked); file versions: loader
1.0.2.4555, upscaler 4.1.2.4555, frame generation 4.0.2.4555. Together 72,981,808 bytes (69.6 MiB) added to the game
package. `source/` keeps the layout of the SDK's `Kits/FidelityFX/`, because the files include each other by relative
paths (`../../api/include/ffx_api.h`).

The rest of `source/` is built for Linux alone. Every file of it is in the MIT list of `license.md` and keeps its header;
each was checked against the blob hash of the tag's tree before the changes below.

| Here | Files | Bytes | What it is |
| --- | ---: | ---: | --- |
| `source/api/internal/` | 24 | 435,946 | the ffx-api itself: contexts, providers, the shaders' common part |
| `source/backend/vk/` | 3 | 247,902 | the Vulkan backend |
| `source/framegeneration/fsr3/include/`, `internal/`, `../internal/` | 57 | 584,583 | optical flow and frame interpolation with their shaders |
| `source/framegeneration/fsr3/vk/` | 15 | 326,100 | the swap chain of the frame generation |
| `source/upscalers/fsr3/` | 40 | 526,142 | the FSR 3.1 upscaler with its shaders |

Left out: the FSR 2 provider, the DirectX 12 side, the samples.

## What is changed in AMD's files

All of it for clang, Linux and its drivers; the behaviour is AMD's.

| File under `source/` | Change |
| --- | --- |
| `upscalers/fsr3/include/gpu/fsr3upscaler/ffx_fsr3upscaler_callbacks_hlsl.h`, `framegeneration/fsr3/include/gpu/frameinterpolation/ffx_frameinterpolation_callbacks_hlsl.h`, `framegeneration/fsr3/include/gpu/opticalflow/ffx_opticalflow_callbacks_hlsl.h` | `[[vk::image_format("r32ui")]]` before the 13 `RWTexture2D<FfxUInt32>` the shaders use atomically: SPIR-V allows no atomic on an image of an unknown format, and the DXC of `Externals/dxc` reports it |
| `api/internal/ffx_provider.h` | includes `ffx_provider_external.h` (`port/`) before `InternalContextHeader`, which needs its type complete |
| `api/internal/ffx_internal_types.h` | `FFX_SDK_DEFAULT_CONTEXT_SIZE` counts `wchar_t` by its size: it has four bytes here |
| `framegeneration/fsr3/vk/FrameInterpolationSwapchainVK.cpp` | the pointer to the wait callback is cast by `reinterpret_cast` |
| `backend/vk/ffx_vk.cpp` | memory of the device that the processor sees is taken where the device has no other: every type of a processor's own graphics can be such, and no context could be made there |

## What is ours: `port/`

| File | What it is |
| --- | --- |
| `shader_blobs.cpp` | the program `ffx_shader_blobs`, in the place of AMD's `FidelityFX_SC` (Windows only): compiles a shader in all its variants with the DXC of `Externals/dxc` and writes the headers `ffx_*_shaderblobs.cpp` include, in AMD's own form |
| `providers.cpp`, `ffx_provider_external.h` | the list of the providers there are: FSR 3.1 upscaling, FSR 3 frame generation, its swap chain. No provider comes from a driver |
| `vulkan_calls.h`, `vulkan_calls.cpp`, `include/ffx_vulkan.h` | the sources call Vulkan by its names; the program links no Vulkan loader, so the names are pointers that `ffxSetVulkanCalls` fills |
| `Windows.h`, `synchapi.h`, `win32.cpp`, `crt.h` | the few calls of Win32 and of Microsoft's C library the swap chain's threads use, over the system's own threads |
| `miniz.h`, `git_hash_branch.h` | names two sources include: unpacking is that of `Externals/zlib` |

## Build and runtime use

Windows (`cmake/XRay.Dependencies.Windows.cmake`):

- `AMD::FidelityFXAPI`: headers only. Include directories are the three `source/*/include` roots,
  so code includes `<ffx_api.h>`, `<ffx_api_loader.h>`, `<vk/ffx_api_vk.h>`, `<ffx_upscale.h>`,
  `<ffx_framegeneration.h>`, `<vk/ffx_api_framegeneration_vk.h>`. The renderer loads
  `<exe dir>\amd_fidelityfx_loader_vk.dll` by absolute path and fills an `ffxFunctions` table with
  `ffxLoadFunctions()` (`da_ffx_vk.cpp`); it loads `amd_fidelityfx_framegeneration_vk.dll` itself first, to route
  that DLL's swap chain imports through Streamline. `ffx_api_loader.h` compiles to nothing unless `_WINDOWS` is
  defined; the engine's MSVC flags define it (`/D_WINDOWS`).
- `xray_stage_windows_runtime` copies the three DLLs next to `xrEngine.exe`, and
  `packaging/dead-air-x64/installer/runtime-files.txt` lists them. The loader finds the upscaler and
  frame generation DLLs next to itself.

Linux (`CMakeLists.txt` of this folder):

- `AMD::FidelityFXAPI` is the static library `ffx_vulkan`, a part of the program: nothing of FSR lies beside it.
- The shaders are compiled at build time into the build tree, one custom command for each shader and precision; a header
  is made anew only when its shader, `ffx_shader_blobs` or the pinned DXC changes. The first build takes some minutes for
  it. Nothing generated is kept here: the same DXC makes the same headers.
- `Platform/Linux/da_ffx_vk.cpp` of the renderer calls `ffxSetVulkanCalls` once the device is there and fills the same
  `ffxFunctions` table as on Windows; everything after that is shared (`Platform/da_upscaler_fsr_vk.cpp`,
  `da_framegen_fsr_vk.cpp`).
- `GrizzlyTests` proves it without a window on any driver, a software one included: the suite `upscale` upscales a known
  picture, the suite `framegen` presents through the swap chain and looks at the generated pictures.

Windows is checked in game with `tools/qa/water/upscaler_tour.lua` (FSR Quality, FSR with frame generation): the provider each
context got is in the log's `[FSR]` and `[FSR FG]` ready lines.

## Updating

List the tag's tree through `https://api.github.com/repos/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/git/trees/<tag>?recursive=1`,
download the same paths from `raw.githubusercontent.com`, compare each file with the blob hash of the
tree, check the AMD signatures of the DLLs, replace the files here, make the changes of the table above again where they are
still needed, run the suites `upscale` and `framegen` on
Linux and the in-game check `tools/qa/water/upscaler_tour.lua` on Windows, and update this file and the entry in `docs/dead-air/DEPENDENCIES.md`.
