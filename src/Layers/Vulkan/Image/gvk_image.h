// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The image library of the Vulkan renderer (xrVulkanImage): what the renderer needs of DirectXTex and WIC and
// nothing else. It includes no Windows header and no engine header. The normative text is
// docs/dead-air/vulkan-native/IMAGES.md.
//
//   DDS reader   describe_dds / decode_dds   a file described in place (offsets and pitches into the mapped
//                                            file); the legacy pixel formats that need a conversion are
//                                            decoded into a buffer of the caller's
//   KTX2 reader  describe_ktx2               the same description of a KTX2 file, always in place
//                describe_texture            either container, told by its magic
//   pixels       convert_image / resize_box / generate_mips_point / transform_scanlines
//   BC encoder   compress_bc1                a vendored encoder (Externals/stb/stb_dxt.h)
//   writers      write_png / write_jpeg / write_tga / write_dds
//
// Thread safety: every function is reentrant and keeps no state.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace gvk::image
{
// The values are the numbers of the DXGI_FORMAT enumeration, so a file's DX10 header and a captured
// resource's format pass through unchanged. The interface task maps this enumeration to gvk::Format.
// Formats of the planar and video families are listed for completeness; the library refuses them.
#define GVK_IMAGE_FORMATS(X)                                                                                         \
    X(R32G32B32A32_Typeless, 1) X(R32G32B32A32_Float, 2) X(R32G32B32A32_Uint, 3) X(R32G32B32A32_Sint, 4)           \
    X(R32G32B32_Typeless, 5) X(R32G32B32_Float, 6) X(R32G32B32_Uint, 7) X(R32G32B32_Sint, 8)                       \
    X(R16G16B16A16_Typeless, 9) X(R16G16B16A16_Float, 10) X(R16G16B16A16_Unorm, 11) X(R16G16B16A16_Uint, 12)       \
    X(R16G16B16A16_Snorm, 13) X(R16G16B16A16_Sint, 14) X(R32G32_Typeless, 15) X(R32G32_Float, 16)                  \
    X(R32G32_Uint, 17) X(R32G32_Sint, 18) X(R32G8X24_Typeless, 19) X(D32_Float_S8X24_Uint, 20)                     \
    X(R32_Float_X8X24_Typeless, 21) X(X32_Typeless_G8X24_Uint, 22) X(R10G10B10A2_Typeless, 23)                     \
    X(R10G10B10A2_Unorm, 24) X(R10G10B10A2_Uint, 25) X(R11G11B10_Float, 26) X(R8G8B8A8_Typeless, 27)               \
    X(R8G8B8A8_Unorm, 28) X(R8G8B8A8_Unorm_Srgb, 29) X(R8G8B8A8_Uint, 30) X(R8G8B8A8_Snorm, 31)                    \
    X(R8G8B8A8_Sint, 32) X(R16G16_Typeless, 33) X(R16G16_Float, 34) X(R16G16_Unorm, 35) X(R16G16_Uint, 36)         \
    X(R16G16_Snorm, 37) X(R16G16_Sint, 38) X(R32_Typeless, 39) X(D32_Float, 40) X(R32_Float, 41) X(R32_Uint, 42)   \
    X(R32_Sint, 43) X(R24G8_Typeless, 44) X(D24_Unorm_S8_Uint, 45) X(R24_Unorm_X8_Typeless, 46)                    \
    X(X24_Typeless_G8_Uint, 47) X(R8G8_Typeless, 48) X(R8G8_Unorm, 49) X(R8G8_Uint, 50) X(R8G8_Snorm, 51)          \
    X(R8G8_Sint, 52) X(R16_Typeless, 53) X(R16_Float, 54) X(D16_Unorm, 55) X(R16_Unorm, 56) X(R16_Uint, 57)        \
    X(R16_Snorm, 58) X(R16_Sint, 59) X(R8_Typeless, 60) X(R8_Unorm, 61) X(R8_Uint, 62) X(R8_Snorm, 63)             \
    X(R8_Sint, 64) X(A8_Unorm, 65) X(R1_Unorm, 66) X(R9G9B9E5_Sharedexp, 67) X(R8G8_B8G8_Unorm, 68)                \
    X(G8R8_G8B8_Unorm, 69) X(BC1_Typeless, 70) X(BC1_Unorm, 71) X(BC1_Unorm_Srgb, 72) X(BC2_Typeless, 73)         \
    X(BC2_Unorm, 74) X(BC2_Unorm_Srgb, 75) X(BC3_Typeless, 76) X(BC3_Unorm, 77) X(BC3_Unorm_Srgb, 78)              \
    X(BC4_Typeless, 79) X(BC4_Unorm, 80) X(BC4_Snorm, 81) X(BC5_Typeless, 82) X(BC5_Unorm, 83) X(BC5_Snorm, 84)    \
    X(B5G6R5_Unorm, 85) X(B5G5R5A1_Unorm, 86) X(B8G8R8A8_Unorm, 87) X(B8G8R8X8_Unorm, 88)                          \
    X(R10G10B10_Xr_Bias_A2_Unorm, 89) X(B8G8R8A8_Typeless, 90) X(B8G8R8A8_Unorm_Srgb, 91)                          \
    X(B8G8R8X8_Typeless, 92) X(B8G8R8X8_Unorm_Srgb, 93) X(BC6H_Typeless, 94) X(BC6H_Uf16, 95) X(BC6H_Sf16, 96)     \
    X(BC7_Typeless, 97) X(BC7_Unorm, 98) X(BC7_Unorm_Srgb, 99) X(AYUV, 100) X(Y410, 101) X(Y416, 102)             \
    X(NV12, 103) X(P010, 104) X(P016, 105) X(Opaque420, 106) X(YUY2, 107) X(Y210, 108) X(Y216, 109)               \
    X(NV11, 110) X(AI44, 111) X(IA44, 112) X(P8, 113) X(A8P8, 114) X(B4G4R4A4_Unorm, 115)                          \
    X(A4B4G4R4_Unorm, 191)

enum class Format : uint32_t
{
    Unknown = 0,
#define GVK_IMAGE_FORMAT_ENTRY(name, value) name = value,
    GVK_IMAGE_FORMATS(GVK_IMAGE_FORMAT_ENTRY)
#undef GVK_IMAGE_FORMAT_ENTRY
};

// The name of a format ("BC1_Unorm"), "Unknown" for a value outside the enumeration.
const char* format_name(Format format) noexcept;

// What the library knows of a format's layout.
bool is_valid(Format format) noexcept;
bool is_compressed(Format format) noexcept;   // BC1-BC7
bool is_packed(Format format) noexcept;       // R8G8_B8G8, G8R8_G8B8, YUY2, Y210, Y216
bool is_planar_or_video(Format format) noexcept;
bool is_typeless(Format format) noexcept;
bool is_srgb(Format format) noexcept;
Format make_srgb(Format format) noexcept;     // the format itself when it has no sRGB twin
Format make_linear(Format format) noexcept;   // the format itself when it is not sRGB
uint32_t bits_per_pixel(Format format) noexcept;  // 0 for Unknown; the average for a block format

// Row and slice pitch of one image of `width` x `height` pixels, in bytes: byte-aligned rows for the
// uncompressed formats, whole 4x4 blocks for BC1-BC7. False for a format the library does not lay out.
bool compute_pitch(Format format, uint32_t width, uint32_t height, size_t& row_pitch, size_t& slice_pitch) noexcept;

// -------------------------------------------------------------------------------------------------------------
// Results

enum class Status : uint32_t
{
    Ok = 0,
    InvalidArgument,
    NotDds,        // no DDS magic
    Truncated,     // the file ends before the header or before the pixels it announces
    BadHeader,     // a header field no reader accepts
    Unsupported,   // a well-formed file of a kind the library does not handle
    TooLarge,      // a size past the limits of a GPU texture
    OutOfMemory,
};

struct Result
{
    Status status = Status::Ok;
    const char* reason = "";   // a static sentence, empty when Ok

    bool ok() const noexcept { return status == Status::Ok; }
    explicit operator bool() const noexcept { return ok(); }
};

// -------------------------------------------------------------------------------------------------------------
// DDS reader

enum class Dimension : uint32_t
{
    Tex1D = 2,
    Tex2D = 3,
    Tex3D = 4,
};

enum class AlphaMode : uint32_t
{
    Unknown = 0,
    Straight = 1,
    Premultiplied = 2,
    Opaque = 3,
    Custom = 4,
};

struct DdsReadOptions
{
    // Header leniency the engine always asks for: the known variants of a header's sizes (24), a mip count
    // larger than a chain of the size can have, a cube array whose count was written as faces.
    bool permissive = true;
    // A texture an old system could not show: 565, 5551 and 4444 become R8G8B8A8_Unorm; B8G8R8 formats become
    // R8G8B8A8 (a swizzle); both are fallbacks of the loader's retries and off by default.
    bool no_16bpp = false;
    bool force_rgb = false;
    // The mips of the top of the chain that are left out (texture quality). A cube map never skips; a volume
    // skips only with skip_volumes. At least one mip stays.
    uint32_t skip_mips = 0;
    bool skip_volumes = false;
    // The larger side a skipped chain keeps at least: a texture that is small already loses no mip.
    uint32_t kept_side = 0;
    // A KTX2 file's sRGB format is described as its linear twin: the renderer shades the colours as they are
    // stored until it samples sRGB textures (IMAGES.md, section 6). A DDS file keeps its format.
    bool srgb_as_linear = false;
};

// The mips of the top the options leave out of a chain of `mips` whose larger side is `side`.
constexpr uint32_t skipped_mips(const DdsReadOptions& options, uint32_t mips, uint32_t side)
{
    uint32_t skip = options.skip_mips < mips ? options.skip_mips : mips - 1;
    while (skip && (side >> skip) < options.kept_side)
        --skip;
    return skip;
}

// One stored subresource of an array item, or of a volume mip with all its slices (depth > 1: the slices
// follow one another, each slice_pitch bytes).
struct Subresource
{
    uint64_t offset = 0;      // into the file when DdsImage::in_place, else into the decoded buffer
    uint32_t array_layer = 0; // 0 for a volume; a cube map has 6 layers per cube, face order +X -X +Y -Y +Z -Z
    uint32_t mip = 0;         // the mip's number in the file (the skipped ones are absent from the list)
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 1;
    uint32_t row_pitch = 0;
    uint64_t slice_pitch = 0;
    // Where the file stores it (equal to offset, row_pitch and slice_pitch when the description is in place).
    uint64_t file_offset = 0;
    uint32_t file_row_pitch = 0;
    uint64_t file_slice_pitch = 0;
};

// What a DDS file is, as DirectXTex's TexMetadata says it, plus where its subresources lie.
struct DdsInfo
{
    Format format = Format::Unknown;   // the format the pixels have after the options (and a decode)
    Dimension dimension = Dimension::Tex2D;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 1;
    uint32_t array_size = 1;           // a cube map counts its faces (6 per cube)
    uint32_t mip_count = 1;            // of the file, before skipping
    bool cube = false;
    AlphaMode alpha_mode = AlphaMode::Unknown;
    uint32_t misc_flags = 0;           // the DX10 header's miscFlag without the cube bit
    uint32_t misc_flags2 = 0;
};

struct DdsImage
{
    DdsInfo info;
    // False when the file's pixels are not what `info.format` says (a legacy format that needs a conversion):
    // decode_dds fills a buffer of `decoded_size` bytes and the offsets of `subresources` lie in it.
    bool in_place = true;
    size_t decoded_size = 0;
    // The mips that are kept: width, height and depth of the first kept level, and their count. The list is
    // ordered by array layer, then by mip.
    uint32_t first_mip = 0;
    uint32_t kept_mips = 0;
    uint32_t kept_width = 0;
    uint32_t kept_height = 0;
    uint32_t kept_depth = 1;
    std::vector<Subresource> subresources;
    // The decode's plan (opaque to callers).
    uint32_t source_kind = 0;
    uint32_t source_format = 0;
    uint32_t palette_offset = 0;
    bool plan_set_alpha = false;
};

// Describes a file in place. `data` stays mapped for as long as the offsets are used.
Result describe_dds(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out);

// Writes the pixels of a description that is not in place into `destination` (decoded_size bytes).
Result decode_dds(const void* data, size_t size, const DdsImage& image, void* destination, size_t destination_size);

// -------------------------------------------------------------------------------------------------------------
// KTX2 reader
// True when the data starts with the KTX2 identifier.
bool is_ktx2(const void* data, size_t size) noexcept;
// Describes a KTX2 file in place, in the DDS reader's terms (the options' skip rules included). A file whose pixels
// are not stored as the GPU samples them is refused: a supercompressed one, one without a Vulkan format.
Result describe_ktx2(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out);
// describe_ktx2 for a KTX2 file, describe_dds for anything else.
Result describe_texture(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out);

// -------------------------------------------------------------------------------------------------------------
// Images in memory

// A view of one picture: a 2D image, or one slice.
struct ImageView
{
    Format format = Format::Unknown;
    uint32_t width = 0;
    uint32_t height = 0;
    size_t row_pitch = 0;
    const uint8_t* pixels = nullptr;
};

// An owned picture with tightly packed rows (row pitch of compute_pitch).
struct Image
{
    Format format = Format::Unknown;
    uint32_t width = 0;
    uint32_t height = 0;
    size_t row_pitch = 0;
    std::vector<uint8_t> pixels;

    ImageView view() const noexcept { return { format, width, height, row_pitch, pixels.data() }; }
    uint8_t* row(uint32_t y) noexcept { return pixels.data() + size_t(y) * row_pitch; }
    const uint8_t* row(uint32_t y) const noexcept { return pixels.data() + size_t(y) * row_pitch; }
};

// Allocates a zeroed picture. Compressed formats are refused (they are made by compress_bc1).
Result make_image(Format format, uint32_t width, uint32_t height, Image& out);

// A picture in the form a mapped readback gives it (rows `row_pitch` apart) copied tightly.
Result copy_image(const ImageView& source, Image& out);

// -------------------------------------------------------------------------------------------------------------
// Pixel services

// Convert() with the default filter: an uncompressed, non-planar, non-typeless format to another. A conversion
// between a linear format and an sRGB one converts the colours, as DirectXTex's default does; the source
// formats are those load_scanline reads, the targets are R8G8B8A8, B8G8R8A8 and B8G8R8X8 (each linear or sRGB),
// R10G10B10A2_Unorm, R16G16B16A16_Unorm, R16G16B16A16_Float and R32G32B32A32_Float.
Result convert_image(const ImageView& source, Format target, Image& out);

// Resize with the box filter (TEX_FILTER_BOX, the custom filter): the area of the source under a target pixel
// is averaged; no upscaling filter is offered.
Result resize_box(const ImageView& source, uint32_t width, uint32_t height, Image& out);

// GenerateMipMaps(TEX_FILTER_POINT | FORCE_NON_WIC) of one 2D image: `levels` counts the source too (0 asks for
// the whole chain down to 1x1), out[0] is the level below the source, which is not copied.
Result generate_mips_point(const ImageView& source, uint32_t levels, std::vector<Image>& out);

// TransformImage() for one 2D image: `transform` gets the four-float rows of a width of the source, converted
// to float, and writes the same count of output rows; the result has the source's format, as DirectXTex's.
using ScanlineTransform = std::function<void(float* rgba_out, const float* rgba_in, uint32_t width, uint32_t y)>;
Result transform_scanlines(const ImageView& source, const ScanlineTransform& transform, Image& out);

// One row of any uncompressed format as float RGBA (what the transform callback reads); `count` pixels.
bool load_scanline(Format format, const void* source, size_t source_bytes, float* rgba, uint32_t count) noexcept;

// -------------------------------------------------------------------------------------------------------------
// Block compression

// Compress(BC1_Unorm, TEX_COMPRESS_DEFAULT): the picture is converted to 8-bit RGBA first; alpha is ignored
// (a BC1 block of the opaque mode), as the picture of a save needs. `out` has the format
// BC1_Unorm and the row pitch of a row of blocks.
Result compress_bc1(const ImageView& source, Image& out);

// -------------------------------------------------------------------------------------------------------------
// Writers

struct JpegOptions
{
    // WIC's ImageQuality: 0.9 is WIC's own default; the cine frames ask 0.96.
    float quality = 0.9f;
    // WIC's JpegYCrCbSubsampling: false is 4:2:0 (the default of WIC), true is 4:4:4.
    bool full_chroma = false;
};

// PNG of an 8-bit picture: R8G8B8A8_Unorm(_Srgb) and B8G8R8A8_Unorm(_Srgb) keep their alpha, B8G8R8X8_Unorm
// and the X formats are written as RGB, R8_Unorm as grey. Any other format is refused (convert first).
Result write_png(const ImageView& source, std::vector<uint8_t>& out);

// JPEG: the colour of the same formats, alpha dropped.
Result write_jpeg(const ImageView& source, const JpegOptions& options, std::vector<uint8_t>& out);

// TGA (SaveToTGAMemory): the uncompressed, top-left origin file DirectXTex writes for R8G8B8A8, B8G8R8A8,
// B8G8R8X8 (24 bit), R8_Unorm, A8_Unorm, B5G5R5A1.
Result write_tga(const ImageView& source, std::vector<uint8_t>& out);

// DDS (SaveToDDSMemory / SaveToDDSFile). `images` holds every subresource in file order: array layer by layer,
// each layer's mips from the top; a volume's slices follow one another per mip.
struct DdsWriteInfo
{
    Format format = Format::Unknown;
    Dimension dimension = Dimension::Tex2D;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 1;
    uint32_t array_size = 1;
    uint32_t mip_count = 1;
    bool cube = false;
    AlphaMode alpha_mode = AlphaMode::Unknown;
};

enum class DdsHeaderStyle : uint32_t
{
    Default,      // the old header where the format has one (DDS_FLAGS_NONE), the DX10 header otherwise
    LegacyOnly,   // DDS_FLAGS_FORCE_DX9_LEGACY: refused when the format or the layout has no old header
    Dx10,         // DDS_FLAGS_FORCE_DX10_EXT
};

Result write_dds(const DdsWriteInfo& info, const std::vector<ImageView>& images, DdsHeaderStyle style,
    std::vector<uint8_t>& out);

}  // namespace gvk::image
