# Image library of the Vulkan renderer (xrVulkanImage)

Card I1 of `PLAN.md`. The library replaces what the Vulkan renderer uses of DirectXTex and WIC. It lives in
`src/Layers/Vulkan/Image/` (namespace `gvk::image`, one header `gvk_image.h`), has no Direct3D, DXGI, WIC or
DirectXTex dependency, and links two vendored single-header encoders from `Externals/stb`. Formats are the
DXGI numeric values, so a `Format` converts to a `DXGI_FORMAT` by a cast.

## 1. Calls of DirectXTex and WIC in the five files

| File:line | Call | Arguments | Use | Replacement |
|---|---|---|---|---|
| `xrRenderDX11/dx11Texture.cpp:125` | `GetMetadataFromDDSMemory` | `DDS_FLAGS_PERMISSIVE` | Description of a DDS before a compressed upload | `describe_dds` |
| `dx11Texture.cpp:126` | `IsCompressed` | metadata format | Compressed formats only take the path | `is_compressed` |
| `dx11Texture.cpp:156` | `ComputePitch` | format, mip width, mip height | Row and slice pitch of a mip | `compute_pitch` (also `Subresource::file_row_pitch`) |
| `dx11Texture.cpp:353-389` | `LoadFromDDSMemory` | `DDS_FLAGS_PERMISSIVE`; header size 128 rewritten to 124 first (375-387) | Texture load | `describe_dds` + `decode_dds` (the size quirk is accepted by `DdsReadOptions::permissive`) |
| `dx11Texture.cpp:410-421` | `TexMetadata` fields, `IsCompressed` | dimension, array size, mips, misc flags | Choice of D3D resource, volume, cube | `DdsInfo`, `is_compressed` |
| `dx11Texture.cpp:429` | `CreateTexture` (`CREATETEX_DEFAULT`) | image array, metadata | Immutable resource | Not in the library: I2 builds the Vulkan image from `DdsImage::subresources` |
| `dx11Texture.cpp:441` | `DDS_FLAGS_NO_16BPP` | set when 16-bit formats are unsupported | Expand 565 / 5551 / 4444 | `DdsReadOptions::no_16bpp` |
| `dx11Texture.cpp:443` | `DDS_FLAGS_FORCE_RGB` | set when BGR formats are unsupported | Swizzle BGR to RGB | `DdsReadOptions::force_rgb` |
| `xrRenderDX11/dx11r_screenshot.cpp:254` | `SaveToWICMemory` JPEG | `WIC_FLAGS_NONE`, `GUID_WICPixelFormat24bppBGR`, `ImageQuality` 0.96, `JpegYCrCbSubsampling` 4:4:4 | Cinema frames | `write_jpeg` with `JpegOptions{ 0.96f, true }` |
| `dx11r_screenshot.cpp:268`, `389` | `SaveToWICMemory` JPEG | `WIC_FLAGS_NONE`, WIC defaults (0.9, 4:2:0) | Video and screenshot JPEG | `write_jpeg` with `JpegOptions{}` |
| `dx11r_screenshot.cpp:275` | `Resize` | `GAMESAVE_SIZE` square, `TEX_FILTER_BOX` | Save-game thumbnail | `resize_box` |
| `dx11r_screenshot.cpp:280` | `Compress` | `DXGI_FORMAT_BC1_UNORM`, `TEX_COMPRESS_DEFAULT \| TEX_COMPRESS_PARALLEL` | Thumbnail | `compress_bc1` |
| `dx11r_screenshot.cpp:285` | `SaveToDDSMemory` | `DDS_FLAGS_FORCE_DX9_LEGACY` | Thumbnail file | `write_dds` with `DdsHeaderStyle::LegacyOnly` |
| `dx11r_screenshot.cpp:409` | `SaveToTGAMemory` | one image | TGA screenshot | `write_tga` |
| `xrRender/da_trees_bake.cpp:1387` | `LoadFromDDSMemory` | `DDS_FLAGS_PERMISSIVE` | Baked atlas load | `describe_dds` + `decode_dds` |
| `da_trees_bake.cpp:1390` | `CreateTexture` | images, metadata | Resource | I2 (as above) |
| `da_trees_bake.cpp:1918` | `CaptureTexture` | device, context, resource | Readback for the dump | I2 (GPU readback fills an `ImageView`) |
| `da_trees_bake.cpp:1938` | `SaveToDDSFile` | all images, metadata, `DDS_FLAGS_NONE` | Dump | `write_dds` with `DdsHeaderStyle::Default` (file write by the caller) |
| `da_trees_bake.cpp:1943` | `Convert` | `R8G8B8A8_UNORM`, `TEX_FILTER_DEFAULT`, `TEX_THRESHOLD_DEFAULT` | RGBA copy for the PNG | `convert_image` |
| `da_trees_bake.cpp:1945` | `SaveToWICFile` PNG | `WIC_FLAGS_NONE`, `WIC_CODEC_PNG` | PNG of the top level | `write_png` |
| `xrRenderPC_R4/r4_rendertarget_build_textures.cpp:270` | `GenerateMipMaps` | `TEX_FILTER_POINT \| TEX_FILTER_FORCE_NON_WIC`, all levels | Noise texture mips | `generate_mips_point` |
| `xrRenderPC_R4/r4_rendertarget_phase_cloud_map.cpp:139`, `160` | `CaptureTexture` | render target | Readback | I2 |
| `r4_rendertarget_phase_cloud_map.cpp:151`, `166`, `181` | `SaveToWICFile` PNG | `WIC_FLAGS_NONE`, `WIC_CODEC_PNG` | Dumps | `write_png` |
| `r4_rendertarget_phase_cloud_map.cpp:161`, `176` | `Convert` | `B8G8R8X8_UNORM`, `TEX_FILTER_DEFAULT`, threshold 0 | Dump format | `convert_image` |
| `r4_rendertarget_phase_cloud_map.cpp:171` | `TransformImage` | lambda: splat W, W = 1 | Transmittance as grey | `transform_scanlines` (rows as float RGBA) |

## 2. Interface (`gvk_image.h`)

All functions return `Result` (`Status`, message) or `bool`; no exceptions leave the library.

- Formats: `format_name`, `is_valid`, `is_compressed`, `is_packed`, `is_planar_or_video`, `is_typeless`, `is_srgb`,
  `make_srgb`, `make_linear`, `bits_per_pixel`, `compute_pitch`.
- DDS read: `describe_dds(data, size, DdsReadOptions, DdsImage&)` gives the metadata (`DdsInfo`), the output
  format and one `Subresource` per mip and layer (offset, pitches, slice count). Pixels are used in place when
  `DdsImage::in_place`; otherwise (legacy expansions, swizzles, palettes) `decode_dds(data, size, image, dst,
  dst_size)` writes them to a buffer of `decoded_size` bytes. Options: `permissive`, `no_16bpp`, `force_rgb`,
  `skip_mips` (never for cubes; volumes only with `skip_volumes`; at least one mip stays), `skip_volumes`.
- Images: `Image` (owns pixels), `ImageView` (borrows), `make_image`, `copy_image`.
- Pixels: `convert_image`, `resize_box`, `generate_mips_point`, `transform_scanlines`, `load_scanline`.
- Compression: `compress_bc1`.
- Writers: `write_png`, `write_jpeg(JpegOptions)`, `write_tga`, `write_dds(DdsWriteInfo, views, DdsHeaderStyle)`.

## 3. Behaviour and deviations from DirectXTex and WIC

- DDS description and pixels equal DirectXTex's for every file the check met (60 formats, see section 5). A DX10
  header or strict mode refuses a mip chain longer than the extent allows; the old header clamps it.
- Video, planar and palettised-video formats (NV12, P010, Y410, Y416, AYUV, Y210, Y216, ...) are refused with
  `Status::Unsupported`; the renderer never loads them.
- `no_16bpp` and `force_rgb` also apply to files with a DX10 header (DirectXTex applies them to the old header only).
- `convert_image` targets are the four-channel colour formats: R8G8B8A8, B8G8R8A8, B8G8R8X8 (each also sRGB),
  R10G10B10A2_Unorm, R16G16B16A16_Unorm and _Float, R32G32B32A32_Float. Luma and channel selection for one or two
  channel targets (DirectXTex's grey rules) are not reproduced; such a request is refused. Rules kept: sRGB
  conversion only when exactly one side is sRGB; snorm to unorm is `v * 0.5 + 0.5`; float saturates; a red-only
  source repeats red, an alpha-only source fills the colour of an opaque target.
- `resize_box` is an exact area average in float. DirectXTex's own box filter needs an exact 2x ratio and WIC's
  Fant filter is not reproducible bit for bit; the thumbnail therefore differs from the old output by rounding only
  (measured against WIC, documented in the check).
- `generate_mips_point` reproduces `TEX_FILTER_POINT | TEX_FILTER_FORCE_NON_WIC` exactly (16.16 source index, each
  level from the previous one).
- `compress_bc1` uses `stb_dxt` at high quality, alpha forced opaque, edge pixels replicated into the 4x4 padding.
  The blocks are not bit-identical to DirectXTex's (the codecs differ); the check holds the PSNR to the reference.
- `write_jpeg`: the encoder is stb. Subsampling follows quality as stb does it (up to 0.90 gives 4:2:0, above gives
  4:4:4); `full_chroma` raises the quality to at least 0.91, otherwise the quality is capped to 0.90, so the two
  options are coupled. The bytes differ from WIC's; the decoded picture is held to a PSNR bound.
- `write_png` accepts 8-bit RGBA, BGRA, BGRX and R8; convert other formats first (WIC refused two-channel images
  too, see `da_trees_bake.cpp:1939`).
- `write_tga` follows `SaveToTGAMemory` (top-left origin, BGRX written as 24-bit, footer written).
- `write_dds` is a port of `SaveToDDSMemory` (`Default`, `LegacyOnly`, `Dx10`); the check reads every output back
  with DirectXTex and compares the description and the pixels.
- HDR colour conversion of WIC (colour contexts) is not replicated; no call of the five files needs it.
- The engine loader's mip-skip pointer arithmetic is wrong for arrays; `describe_dds` returns correct offsets per
  layer and mip, so I2 must use `Subresource::file_offset` and never recompute it.

## 4. Vendored code

| Path | What | Licence |
|---|---|---|
| `Externals/stb/stb_image_write.h` | PNG and JPEG encoders (`STBI_WRITE_NO_STDIO`) | Public domain / MIT (`Externals/stb/LICENSE`) |
| `Externals/stb/stb_dxt.h` | BC1 compressor | Public domain / MIT (`Externals/stb/LICENSE`) |

## 5. The check tool (`tools/vulkan_native/image_check`)

A stand-alone program that links the library and compiles the DirectXTex sources of `Externals` as its reference.
It is built in scratch only and is in no parent CMake file. It compares, for every DDS file given and for a made
corpus (every format the writer produces under the old, legacy-only and DX10 styles, hand-built legacy headers,
damaged and mutated headers): the description, the bytes of every subresource under five option sets (permissive,
strict, `no_16bpp`, `force_rgb`, skip 1), conversions, point mips, box resize, `TransformImage`, BC1, and the PNG,
JPEG, TGA and DDS writers (read back with WIC and DirectXTex). The tolerance is one unit of an 8-bit channel.

Build and run (scratch folder of your choice, never inside the repository):

```
cmake -S tools/vulkan_native/image_check -B <scratch>/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build <scratch>/build
<scratch>/build/image_check.exe [--verbose] [--only dds|ktx2|pixels|writers] [--sample N] <dds files or folders>
```

Exit code 0 means no difference; known and documented deviations are printed as `note: (known)`.

Last result: 62 real DDS files (the texture trees of the repository: gli data, the AGS samples, the QA modules)
and 3637 made buffers. Description 14908 of 14908 equal, pixels 14908 of 14908 equal, DDS writer 1620 of 1620,
acceptance 18495 compared with 0 different (237 documented: video formats refused, the option applied to DX10
headers), conversions, mips, transform, BC1 and the PNG, JPEG and TGA writers 0 different. 60 formats were met.


`--only ktx2` takes every `.ktx2` file of the folders that has a `.dds` file of the same name beside it (made by
`tools/graphics/ktx2.py wrap`): the KTX2 description must equal the DDS one (formats compared without their colour
space) and every subresource's bytes must be equal, plain, with one mip skipped and with three skipped under
`srgb_as_linear`; nine damaged headers must be refused and 400 mutated ones per file must be refused or described
inside the file. Last result: the rig's 36 loose textures (2D, arrays of 188 layers, volumes; BC1, BC3, BC7, RGBA)
and two wrapped as sRGB, 38 pairs, 0 different.

## 6. KTX2

The library reads the Khronos KTX2 container beside DDS (`gvk_ktx2.cpp`: `is_ktx2`, `describe_ktx2`, and
`describe_texture`, which picks the reader by the magic). A KTX2 file is described in the DDS reader's terms
(`DdsImage`), always in place: the pixels are what the GPU samples, so nothing is decoded.

- **What is read.** 1D, 2D, cube, volume and array textures with their mip chains; the Vulkan formats R8, R8G8,
  R8G8B8A8, B8G8R8A8, A2B10G10R10, R16, R16G16 and R16G16B16A16 as unorm and float, R32, R32G32 and R32G32B32A32
  as float, B10G11R11, E5B9G9R9 and BC1-BC7 with their sRGB forms. A Vulkan BC1 without alpha reads as BC1 (they differ only in the alpha of a punch-through
  block). A level count of 0 is the top level alone.
- **What is refused, by name.** A supercompressed file (BasisLZ, Zstandard, zlib: the game's archives compress
  their entries already), a file without a Vulkan format (Basis Universal), an array of volumes, more levels than a
  chain of the size has, a level whose length is not the size of its images, anything past the file's end, the
  DDS reader's size limits.
- **Order and skipping.** The subresources are listed by layer (a cube's six faces as six layers), then by mip, as
  the DDS reader lists them; `skip_mips` and `skip_volumes` act as they do there.
- **Colour space.** The files tag a colour map's format as sRGB, because that is what its values are.
  `DdsReadOptions::srgb_as_linear` describes such a format as its linear twin, and the renderer's loader
  (`texture_load`) and the trees' bake set it: the renderer shades the stored values as they are, the way it shades
  every DDS colour map, until it samples colour maps as sRGB. A DDS file keeps its format.
- **Which file of a name.** `texture_file` (`da_texload.h`) is the lookup of a texture's file in a folder alias:
  of `<name>.dds` and `<name>.ktx2`, the one the file system registered last (`CLocatorAPI::exist_newest`, by the
  order every entry gets when it is registered). So a later archive, a loose file in `gamedata` and a module
  replace a texture in either container, exactly as two files of one name replace each other, and the module
  ledger names the container that lost (`xms_core.cpp`, `mount_entry`). One place - a folder, an archive, a
  module - holds one container of a name: of two there, the later entry wins, and that is the order of the walk
  (the KTX2 in a folder listed by name, an archive's own order inside it). The texture loader, the seasons'
  overlays, the trees' bake and the vegetation's check of its texture arrays use it. A tool that reads the
  game's textures by name follows the same rule.
- **Where it is not.** The loading screen's own pictures (`gvk_loading.cpp`), a level piece's textures (made by
  the editor), the level compiler's `build_details` and the deprecated Direct3D renderers read DDS alone. A module
  ships DDS: the editor bakes DDS and the module catalog's list of extensions has no `.ktx2`.
- **The tool.** `tools/graphics/ktx2.py` makes the files: `make` compresses a PNG, JPEG, TGA or BMP with its
  whole chain (texconv), `wrap` puts a DDS file's pixels into KTX2 as they are, `info` prints what the game reads.
  The maps a material is made of and how each is stored are `docs/dead-air/TEXTURE_MAPS.md`.
