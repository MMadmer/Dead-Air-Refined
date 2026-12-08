// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The DDS reader of the image library: the legacy header and the DX10 extension, 2D, cube, volume and array
// textures, mip chains. A file is described in place (offsets and pitches into the caller's memory); the legacy
// pixel formats that DirectXTex expands or reorders while loading (24-bit RGB, 3:3:2, palettes, the bump-map
// formats, a swapped red and blue) are decoded by decode_dds into a buffer of the caller's.
//
// The header rules, the legacy format table and its matching are DirectXTex's (DirectXTexDDS.cpp, MIT licence),
// because the engine's loader called it with DDS_FLAGS_PERMISSIVE and the game's textures were accepted by it.
#include "gvk_image.h"
#include "gvk_pixels.h"

#include <algorithm>
#include <cstring>

namespace gvk::image
{
namespace
{
using detail::SourceKind;

constexpr uint32_t k_magic = 0x20534444;  // "DDS "
constexpr size_t k_header_bytes = 4 + 124;
constexpr size_t k_dx10_header_bytes = k_header_bytes + 20;

constexpr uint32_t make_fourcc(char a, char b, char c, char d) noexcept
{
    return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) | (uint32_t(uint8_t(d)) << 24);
}

// DDS_PIXELFORMAT flags.
constexpr uint32_t k_alpha_pixels = 0x00000001;
constexpr uint32_t k_alpha = 0x00000002;
constexpr uint32_t k_fourcc = 0x00000004;
constexpr uint32_t k_pal8 = 0x00000020;
constexpr uint32_t k_rgb = 0x00000040;
constexpr uint32_t k_luminance = 0x00020000;
constexpr uint32_t k_bump_luminance = 0x00040000;
constexpr uint32_t k_bump_dudv = 0x00080000;

// DDS_HEADER flags and caps.
constexpr uint32_t k_flag_height = 0x00000002;
constexpr uint32_t k_flag_volume = 0x00800000;
constexpr uint32_t k_caps2_cubemap = 0x00000200;
constexpr uint32_t k_caps2_all_faces = 0x0000fc00 | k_caps2_cubemap;

struct PixelFormat
{
    uint32_t size;
    uint32_t flags;
    uint32_t fourcc;
    uint32_t bit_count;
    uint32_t r_mask;
    uint32_t g_mask;
    uint32_t b_mask;
    uint32_t a_mask;
};

struct Header
{
    uint32_t size;
    uint32_t flags;
    uint32_t height;
    uint32_t width;
    uint32_t pitch_or_linear_size;
    uint32_t depth;
    uint32_t mip_map_count;
    uint32_t reserved1[11];
    PixelFormat pixel_format;
    uint32_t caps;
    uint32_t caps2;
    uint32_t caps3;
    uint32_t caps4;
    uint32_t reserved2;
};
static_assert(sizeof(PixelFormat) == 32 && sizeof(Header) == 124);

struct Dx10Header
{
    uint32_t dxgi_format;
    uint32_t resource_dimension;
    uint32_t misc_flag;
    uint32_t array_size;
    uint32_t misc_flags2;
};
static_assert(sizeof(Dx10Header) == 20);

constexpr uint32_t k_misc_cube = 0x4;

struct LegacyEntry
{
    Format format;
    SourceKind kind;
    bool set_alpha;
    bool premultiplied;
    PixelFormat pf;
};

#define FOURCC_PF(a, b, c, d) { 32, k_fourcc, make_fourcc(a, b, c, d), 0, 0, 0, 0, 0 }
#define NUMBER_PF(n) { 32, k_fourcc, n, 0, 0, 0, 0, 0 }

// The table of DirectXTex's g_LegacyDDSMap, in the same order (the first match wins).
const LegacyEntry k_legacy[] = {
    { Format::BC1_Unorm, SourceKind::None, false, false, FOURCC_PF('D', 'X', 'T', '1') },
    { Format::BC2_Unorm, SourceKind::None, false, false, FOURCC_PF('D', 'X', 'T', '3') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('D', 'X', 'T', '5') },
    { Format::BC2_Unorm, SourceKind::None, false, true, FOURCC_PF('D', 'X', 'T', '2') },
    { Format::BC3_Unorm, SourceKind::None, false, true, FOURCC_PF('D', 'X', 'T', '4') },

    // The swizzled DXT5 variants are returned as BC3.
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('A', '2', 'D', '5') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('x', 'G', 'B', 'R') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('R', 'x', 'B', 'G') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('R', 'B', 'x', 'G') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('x', 'R', 'B', 'G') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('R', 'G', 'x', 'B') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('x', 'G', 'x', 'R') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('G', 'X', 'R', 'B') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('G', 'R', 'X', 'B') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('R', 'X', 'G', 'B') },
    { Format::BC3_Unorm, SourceKind::None, false, false, FOURCC_PF('B', 'R', 'G', 'X') },

    { Format::BC4_Unorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '4', 'U') },
    { Format::BC4_Snorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '4', 'S') },
    { Format::BC5_Unorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '5', 'U') },
    { Format::BC5_Snorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '5', 'S') },

    { Format::BC4_Unorm, SourceKind::None, false, false, FOURCC_PF('A', 'T', 'I', '1') },
    { Format::BC5_Unorm, SourceKind::None, false, false, FOURCC_PF('A', 'T', 'I', '2') },
    { Format::BC5_Unorm, SourceKind::None, false, false, FOURCC_PF('A', '2', 'X', 'Y') },

    { Format::BC6H_Uf16, SourceKind::None, false, false, FOURCC_PF('B', 'C', '6', 'H') },
    { Format::BC7_Unorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '7', 'L') },
    { Format::BC7_Unorm, SourceKind::None, false, false, FOURCC_PF('B', 'C', '7', '\0') },

    { Format::R8G8_B8G8_Unorm, SourceKind::None, false, false, FOURCC_PF('R', 'G', 'B', 'G') },
    { Format::G8R8_G8B8_Unorm, SourceKind::None, false, false, FOURCC_PF('G', 'R', 'G', 'B') },

    { Format::B8G8R8A8_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000 } },
    { Format::B8G8R8X8_Unorm, SourceKind::None, false, false, { 32, k_rgb, 0, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0 } },
    { Format::R8G8B8A8_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 } },
    { Format::R8G8B8A8_Unorm, SourceKind::None, true, false, { 32, k_rgb, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0 } },
    { Format::R16G16_Unorm, SourceKind::None, false, false, { 32, k_rgb, 0, 32, 0x0000ffff, 0xffff0000, 0, 0 } },

    // D3DX reversed the masks of the 10:10:10:2 formats.
    { Format::R10G10B10A2_Unorm, SourceKind::SwizzleRgb10, false, false, { 32, k_rgb | k_alpha_pixels, 0, 32, 0x000003ff, 0x000ffc00, 0x3ff00000, 0xc0000000 } },
    { Format::R10G10B10A2_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 32, 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000 } },

    { Format::R8G8B8A8_Unorm, SourceKind::Rgb24, true, false, { 32, k_rgb, 0, 24, 0xff0000, 0x00ff00, 0x0000ff, 0 } },

    { Format::B5G6R5_Unorm, SourceKind::None, false, false, { 32, k_rgb, 0, 16, 0xf800, 0x07e0, 0x001f, 0 } },
    { Format::B5G5R5A1_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 16, 0x7c00, 0x03e0, 0x001f, 0x8000 } },
    { Format::B5G5R5A1_Unorm, SourceKind::None, true, false, { 32, k_rgb, 0, 16, 0x7c00, 0x03e0, 0x001f, 0 } },

    { Format::R8G8B8A8_Unorm, SourceKind::A8R3G3B2, false, false, { 32, k_rgb | k_alpha_pixels, 0, 16, 0x00e0, 0x001c, 0x0003, 0xff00 } },
    { Format::B5G6R5_Unorm, SourceKind::R3G3B2, false, false, { 32, k_rgb, 0, 8, 0xe0, 0x1c, 0x03, 0 } },

    { Format::R8_Unorm, SourceKind::None, false, false, { 32, k_luminance, 0, 8, 0xff, 0, 0, 0 } },
    { Format::R16_Unorm, SourceKind::None, false, false, { 32, k_luminance, 0, 16, 0xffff, 0, 0, 0 } },
    { Format::R8G8_Unorm, SourceKind::None, false, false, { 32, k_luminance | k_alpha_pixels, 0, 16, 0x00ff, 0, 0, 0xff00 } },
    { Format::R8G8_Unorm, SourceKind::None, false, false, { 32, k_luminance | k_alpha_pixels, 0, 8, 0x00ff, 0, 0, 0xff00 } },

    // NVTT 1 wrote these with RGB instead of LUMINANCE.
    { Format::R8_Unorm, SourceKind::None, false, false, { 32, k_rgb, 0, 8, 0xff, 0, 0, 0 } },
    { Format::R16_Unorm, SourceKind::None, false, false, { 32, k_rgb, 0, 16, 0xffff, 0, 0, 0 } },
    { Format::R8G8_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 16, 0x00ff, 0, 0, 0xff00 } },

    { Format::A8_Unorm, SourceKind::None, false, false, { 32, k_alpha, 0, 8, 0, 0, 0, 0xff } },

    { Format::R16G16B16A16_Unorm, SourceKind::None, false, false, NUMBER_PF(36) },
    { Format::R16G16B16A16_Snorm, SourceKind::None, false, false, NUMBER_PF(110) },
    { Format::R16_Float, SourceKind::None, false, false, NUMBER_PF(111) },
    { Format::R16G16_Float, SourceKind::None, false, false, NUMBER_PF(112) },
    { Format::R16G16B16A16_Float, SourceKind::None, false, false, NUMBER_PF(113) },
    { Format::R32_Float, SourceKind::None, false, false, NUMBER_PF(114) },
    { Format::R32G32_Float, SourceKind::None, false, false, NUMBER_PF(115) },
    { Format::R32G32B32A32_Float, SourceKind::None, false, false, NUMBER_PF(116) },

    { Format::R32_Float, SourceKind::None, false, false, { 32, k_rgb, 0, 32, 0xffffffff, 0, 0, 0 } },

    { Format::R8G8B8A8_Unorm, SourceKind::A8Pal8, false, false, { 32, k_pal8 | k_alpha_pixels, 0, 16, 0, 0, 0, 0xff00 } },
    { Format::R8G8B8A8_Unorm, SourceKind::Pal8, false, false, { 32, k_pal8, 0, 8, 0, 0, 0, 0 } },

    { Format::B4G4R4A4_Unorm, SourceKind::None, false, false, { 32, k_rgb | k_alpha_pixels, 0, 16, 0x0f00, 0x00f0, 0x000f, 0xf000 } },
    { Format::B4G4R4A4_Unorm, SourceKind::None, true, false, { 32, k_rgb, 0, 16, 0x0f00, 0x00f0, 0x000f, 0 } },
    { Format::B4G4R4A4_Unorm, SourceKind::A4L4, false, false, { 32, k_luminance | k_alpha_pixels, 0, 8, 0x0f, 0, 0, 0xf0 } },

    { Format::YUY2, SourceKind::None, false, false, FOURCC_PF('Y', 'U', 'Y', '2') },
    { Format::YUY2, SourceKind::SwizzleUyvy, false, false, FOURCC_PF('U', 'Y', 'V', 'Y') },

    { Format::R8G8_Snorm, SourceKind::None, false, false, { 32, k_bump_dudv, 0, 16, 0x00ff, 0xff00, 0, 0 } },
    { Format::R8G8B8A8_Snorm, SourceKind::None, false, false, { 32, k_bump_dudv, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 } },
    { Format::R16G16_Snorm, SourceKind::None, false, false, { 32, k_bump_dudv, 0, 32, 0x0000ffff, 0xffff0000, 0, 0 } },

    { Format::R8G8B8A8_Unorm, SourceKind::L6V5U5, false, false, { 32, k_bump_luminance, 0, 16, 0x001f, 0x03e0, 0xfc00, 0 } },
    { Format::R8G8B8A8_Unorm, SourceKind::X8L8V8U8, false, false, { 32, k_bump_luminance, 0, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0 } },
    { Format::R10G10B10A2_Unorm, SourceKind::A2W10V10U10, false, false, { 32, k_bump_dudv | k_alpha_pixels, 0, 32, 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000 } },
};

#undef FOURCC_PF
#undef NUMBER_PF

// Everything the legacy matcher decided about a file's pixels.
struct Plan
{
    Format format = Format::Unknown;  // the output format
    SourceKind kind = SourceKind::None;
    bool set_alpha = false;
    bool premultiplied = false;
    Format pitch_format = Format::Unknown;  // the format that gives the file's pitches when kind is None
};

bool match_legacy(const Header& header, const PixelFormat& pf, Plan& plan) noexcept
{
    uint32_t flags = pf.flags;
    const bool nvtt = header.reserved1[9] == make_fourcc('N', 'V', 'T', 'T');
    if (nvtt)
        flags &= ~0xC0000000u;

    const size_t count = std::size(k_legacy);
    size_t index = 0;
    if (pf.size == 0 && pf.flags == 0 && pf.fourcc != 0)
    {
        for (; index < count; ++index)
        {
            const LegacyEntry& entry = k_legacy[index];
            if ((entry.pf.flags & k_fourcc) && pf.fourcc == entry.pf.fourcc)
                break;
        }
    }
    else
    {
        for (; index < count; ++index)
        {
            const LegacyEntry& entry = k_legacy[index];
            if ((flags & k_fourcc) && (entry.pf.flags & k_fourcc))
            {
                if (pf.fourcc == entry.pf.fourcc)
                    break;
            }
            else if (flags == entry.pf.flags && pf.bit_count == entry.pf.bit_count)
            {
                const uint32_t f = entry.pf.flags;
                if (f & k_pal8)
                    break;
                if (f & k_alpha)
                {
                    if (pf.a_mask == entry.pf.a_mask)
                        break;
                }
                else if (f & k_luminance)
                {
                    if (f & k_alpha_pixels)
                    {
                        if (pf.r_mask == entry.pf.r_mask && pf.a_mask == entry.pf.a_mask)
                            break;
                    }
                    else if (pf.r_mask == entry.pf.r_mask)
                    {
                        break;
                    }
                }
                else if (f & k_bump_dudv)
                {
                    if (f & k_alpha_pixels)
                    {
                        if (pf.r_mask == entry.pf.r_mask && pf.a_mask == entry.pf.a_mask)
                            break;
                    }
                    else if (pf.r_mask == entry.pf.r_mask)
                    {
                        break;
                    }
                }
                else if (f & k_alpha_pixels)
                {
                    if (pf.r_mask == entry.pf.r_mask && pf.g_mask == entry.pf.g_mask && pf.b_mask == entry.pf.b_mask &&
                        pf.a_mask == entry.pf.a_mask)
                        break;
                }
                else if (pf.r_mask == entry.pf.r_mask && pf.g_mask == entry.pf.g_mask && pf.b_mask == entry.pf.b_mask)
                {
                    break;
                }
            }
        }
    }
    if (index >= count)
        return false;

    const LegacyEntry& entry = k_legacy[index];
    plan.format = entry.format;
    plan.kind = entry.kind;
    plan.set_alpha = entry.set_alpha;
    plan.premultiplied = entry.premultiplied;
    if (nvtt && (pf.flags & 0x40000000))
        plan.format = make_srgb(plan.format);
    return true;
}

uint32_t max_mips(uint32_t width, uint32_t height, uint32_t depth) noexcept
{
    uint32_t largest = std::max({ width, height, depth });
    uint32_t count = 1;
    while (largest > 1)
    {
        largest >>= 1;
        ++count;
    }
    return count;
}

Result fail(Status status, const char* reason) noexcept
{
    return { status, reason };
}

// The plan's kind for a 16-bit format that no_16bpp widens.
SourceKind wide_kind(Format format) noexcept
{
    switch (format)
    {
    case Format::B5G6R5_Unorm: return SourceKind::B5G6R5;
    case Format::B5G5R5A1_Unorm: return SourceKind::B5G5R5A1;
    case Format::B4G4R4A4_Unorm: return SourceKind::B4G4R4A4;
    case Format::A4B4G4R4_Unorm: return SourceKind::A4B4G4R4;
    default: return SourceKind::None;
    }
}

// The layout of the pixels as the file stores them: `bits` per pixel for an expanded legacy format, the format's
// own pitch otherwise.
bool source_pitch(const Plan& plan, uint32_t width, uint32_t height, size_t& row, size_t& slice) noexcept
{
    const uint32_t bits = detail::source_bits(plan.kind);
    if (bits)
    {
        const uint64_t pitch = (uint64_t(width) * bits + 7) / 8;
        row = static_cast<size_t>(pitch);
        slice = static_cast<size_t>(pitch * height);
        return true;
    }
    return compute_pitch(plan.pitch_format, width, height, row, slice);
}
}  // namespace

Result describe_dds(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out)
{
    out = DdsImage{};
    if (!data)
        return fail(Status::InvalidArgument, "no data");
    if (size < k_header_bytes)
        return fail(Status::Truncated, "the file is shorter than a DDS header");

    uint32_t magic;
    std::memcpy(&magic, data, 4);
    if (magic != k_magic)
        return fail(Status::NotDds, "the file does not start with the DDS magic");

    Header header;
    std::memcpy(&header, static_cast<const uint8_t*>(data) + 4, sizeof(Header));

    // The legacy writers of D3DX count the magic in the header's size: 128 is read as 124.
    const bool permissive = options.permissive;
    if (permissive)
    {
        if (header.size != 24 && header.size != 124 && header.size != 128)
            return fail(Status::Unsupported, "the header size is not a known variant");
        if (header.pixel_format.size != 0 && header.pixel_format.size != 24 && header.pixel_format.size != 32)
            return fail(Status::Unsupported, "the pixel format size is not a known variant");
    }
    else
    {
        if (header.size != 124)
            return fail(Status::Unsupported, "the header size is not 124");
        if (header.pixel_format.size != 32)
            return fail(Status::Unsupported, "the pixel format size is not 32");
    }

    DdsInfo info;
    info.mip_count = header.mip_map_count ? header.mip_map_count : 1;
    Plan plan;
    bool is_dx10 = false;
    size_t data_offset = k_header_bytes;
    const PixelFormat& pf = header.pixel_format;

    if ((pf.flags & k_fourcc) && pf.fourcc == make_fourcc('D', 'X', '1', '0'))
    {
        // The extension header is only valid with the modern sizes.
        if ((header.size != 124 && !(permissive && header.size == 128)) || pf.size != 32)
            return fail(Status::BadHeader, "a DX10 header with a legacy header size");
        if (size < k_dx10_header_bytes)
            return fail(Status::Truncated, "the file is shorter than the DX10 headers");

        is_dx10 = true;
        Dx10Header ext;
        std::memcpy(&ext, static_cast<const uint8_t*>(data) + k_header_bytes, sizeof(ext));
        data_offset = k_dx10_header_bytes;

        info.array_size = ext.array_size ? ext.array_size : 1;
        const auto format = static_cast<Format>(ext.dxgi_format);
        if (!is_valid(format))
            return fail(Status::Unsupported, "the DXGI format is not known to the library");
        if (is_planar_or_video(format))
            return fail(Status::Unsupported, "planar, video and palettized formats are not supported");
        plan.format = format;
        plan.pitch_format = format;

        info.misc_flags = ext.misc_flag & ~k_misc_cube;
        switch (ext.resource_dimension)
        {
        case 2:
            if ((header.flags & k_flag_height) && header.height != 1)
                return fail(Status::BadHeader, "a 1D texture with a height");
            info.dimension = Dimension::Tex1D;
            info.width = header.width;
            info.height = 1;
            info.depth = 1;
            break;
        case 3:
            if (ext.misc_flag & k_misc_cube)
            {
                info.cube = true;
                info.array_size *= 6;
            }
            info.dimension = Dimension::Tex2D;
            info.width = header.width;
            info.height = header.height;
            info.depth = 1;
            break;
        case 4:
            if (!(header.flags & k_flag_volume))
                return fail(Status::BadHeader, "a volume texture without the volume flag");
            if (info.array_size > 1)
                return fail(Status::Unsupported, "an array of volume textures");
            info.dimension = Dimension::Tex3D;
            info.width = header.width;
            info.height = header.height;
            info.depth = header.depth;
            break;
        default: return fail(Status::BadHeader, "an unknown resource dimension");
        }
        info.alpha_mode = static_cast<AlphaMode>(ext.misc_flags2 & 7u);
        info.misc_flags2 = ext.misc_flags2;
    }
    else
    {
        info.array_size = 1;
        if (header.flags & k_flag_volume)
        {
            info.dimension = Dimension::Tex3D;
            info.width = header.width;
            info.height = header.height;
            info.depth = header.depth;
            if (permissive && info.width && info.height && info.depth)
                info.mip_count = std::min(info.mip_count, max_mips(info.width, info.height, info.depth));
        }
        else
        {
            if (header.caps2 & k_caps2_cubemap)
            {
                if ((header.caps2 & k_caps2_all_faces) != k_caps2_all_faces)
                    return fail(Status::Unsupported, "a cube map without all six faces");
                info.array_size = 6;
                info.cube = true;
            }
            info.dimension = Dimension::Tex2D;
            info.width = header.width;
            info.height = header.height;
            info.depth = 1;
            if (permissive && info.width && info.height)
                info.mip_count = std::min(info.mip_count, max_mips(info.width, info.height, 1));
        }

        if (!match_legacy(header, pf, plan))
            return fail(Status::Unsupported, "the pixel format is not a known DDS format");
        if (is_planar_or_video(plan.format))
            return fail(Status::Unsupported, "planar, video and palettized formats are not supported");
        plan.pitch_format = plan.format;
        info.alpha_mode = plan.set_alpha ? AlphaMode::Opaque : (plan.premultiplied ? AlphaMode::Premultiplied : AlphaMode::Unknown);
    }

    // A chain longer than the extent allows (the permissive clamp above applies to the old header only).
    if (info.width && info.height && info.depth
        && info.mip_count > max_mips(info.width, info.height, info.dimension == Dimension::Tex3D ? info.depth : 1))
        return fail(Status::BadHeader, "more mips than the extent allows");

    // A texture of a system that cannot show the BGR formats.
    if (options.force_rgb)
    {
        switch (plan.format)
        {
        case Format::B8G8R8A8_Unorm:
        case Format::B8G8R8A8_Typeless:
        case Format::B8G8R8A8_Unorm_Srgb:
            plan.kind = SourceKind::Swizzle8888;
            plan.format = plan.format == Format::B8G8R8A8_Typeless
                ? Format::R8G8B8A8_Typeless
                : (plan.format == Format::B8G8R8A8_Unorm_Srgb ? Format::R8G8B8A8_Unorm_Srgb : Format::R8G8B8A8_Unorm);
            break;
        case Format::B8G8R8X8_Unorm:
        case Format::B8G8R8X8_Typeless:
        case Format::B8G8R8X8_Unorm_Srgb:
            plan.kind = SourceKind::Swizzle8888;
            plan.set_alpha = true;
            plan.format = plan.format == Format::B8G8R8X8_Typeless
                ? Format::R8G8B8A8_Typeless
                : (plan.format == Format::B8G8R8X8_Unorm_Srgb ? Format::R8G8B8A8_Unorm_Srgb : Format::R8G8B8A8_Unorm);
            break;
        default: break;
        }
    }

    // 16-bit formats widened to 8888.
    if (options.no_16bpp)
    {
        switch (plan.format)
        {
        case Format::B5G6R5_Unorm:
        case Format::B5G5R5A1_Unorm:
        case Format::B4G4R4A4_Unorm:
        case Format::A4B4G4R4_Unorm:
            if (plan.kind == SourceKind::None)
                plan.kind = wide_kind(plan.format);
            if (plan.format == Format::B5G6R5_Unorm)
                plan.set_alpha = true;
            plan.format = Format::R8G8B8A8_Unorm;
            break;
        default: break;
        }
    }

    if (plan.set_alpha)
        info.alpha_mode = AlphaMode::Opaque;
    else if (plan.premultiplied)
        info.alpha_mode = AlphaMode::Premultiplied;

    info.format = plan.format;
    if (!info.width || !info.height || !info.depth || !info.array_size)
        return fail(Status::BadHeader, "a zero dimension");
    if (info.width > 16384 || info.height > 16384 || info.mip_count > 15)
        return fail(Status::TooLarge, "a size beyond what a GPU texture can have");
    if (info.array_size > 2048 || info.depth > 2048)
        return fail(Status::TooLarge, "an array or depth beyond what a GPU texture can have");

    // A palette follows the headers.
    if (plan.kind == SourceKind::Pal8 || plan.kind == SourceKind::A8Pal8)
    {
        out.palette_offset = static_cast<uint32_t>(data_offset);
        data_offset += 256 * sizeof(uint32_t);
        if (size < data_offset)
            return fail(Status::Truncated, "the file ends inside the palette");
    }
    if (size <= data_offset)
        return fail(Status::Truncated, "the file holds no pixels");

    // The permissive reading of a cube array whose count was written as faces.
    auto source_total = [&](uint32_t layers) -> uint64_t {
        uint64_t total = 0;
        uint32_t w = info.width, h = info.height, d = info.depth;
        const uint32_t item_count = info.dimension == Dimension::Tex3D ? 1 : layers;
        for (uint32_t item = 0; item < item_count; ++item)
        {
            w = info.width;
            h = info.height;
            d = info.depth;
            for (uint32_t mip = 0; mip < info.mip_count; ++mip)
            {
                size_t row, slice;
                if (!source_pitch(plan, w, h, row, slice))
                    return UINT64_MAX;
                total += uint64_t(slice) * d;
                w = std::max(1u, w >> 1);
                h = std::max(1u, h >> 1);
                d = std::max(1u, d >> 1);
            }
        }
        return total;
    };

    const uint64_t remaining = size - data_offset;
    uint64_t total = source_total(info.array_size);
    if (total == UINT64_MAX)
        return fail(Status::Unsupported, "the format has no pitch the library can compute");
    if (permissive && info.cube && is_dx10 && total > remaining && (info.array_size % 6) == 0)
    {
        info.array_size /= 6;
        if (info.array_size % 6 != 0)
            return fail(Status::BadHeader, "a cube map needs whole sets of six faces");
        total = source_total(info.array_size);
    }
    if (total > remaining)
        return fail(Status::Truncated, "the pixel data ends before the last subresource");

    // The skip of the top mips.
    uint32_t skip = options.skip_mips;
    if (info.cube || (info.dimension == Dimension::Tex3D && !options.skip_volumes))
        skip = 0;
    skip = std::min(skip, info.mip_count - 1);

    out.info = info;
    out.in_place = plan.kind == SourceKind::None && !plan.set_alpha;
    out.first_mip = skip;
    out.kept_mips = info.mip_count - skip;
    out.kept_width = std::max(1u, info.width >> skip);
    out.kept_height = std::max(1u, info.height >> skip);
    out.kept_depth = std::max(1u, info.depth >> skip);
    out.source_kind = static_cast<uint32_t>(plan.kind);
    out.plan_set_alpha = plan.set_alpha;
    out.source_format = static_cast<uint32_t>(plan.pitch_format);

    const uint32_t layers = info.dimension == Dimension::Tex3D ? 1 : info.array_size;
    out.subresources.reserve(size_t(layers) * out.kept_mips);
    uint64_t file_cursor = data_offset;
    uint64_t decoded_cursor = 0;
    for (uint32_t layer = 0; layer < layers; ++layer)
    {
        uint32_t w = info.width, h = info.height, d = info.depth;
        for (uint32_t mip = 0; mip < info.mip_count; ++mip)
        {
            size_t file_row, file_slice;
            source_pitch(plan, w, h, file_row, file_slice);
            if (mip >= skip)
            {
                Subresource sub;
                sub.array_layer = layer;
                sub.mip = mip;
                sub.width = w;
                sub.height = h;
                sub.depth = d;
                sub.file_offset = file_cursor;
                sub.file_row_pitch = static_cast<uint32_t>(file_row);
                sub.file_slice_pitch = file_slice;
                if (out.in_place)
                {
                    sub.offset = file_cursor;
                    sub.row_pitch = sub.file_row_pitch;
                    sub.slice_pitch = file_slice;
                }
                else
                {
                    size_t row, slice;
                    if (!compute_pitch(info.format, w, h, row, slice))
                        return fail(Status::Unsupported, "the output format has no pitch the library can compute");
                    sub.offset = decoded_cursor;
                    sub.row_pitch = static_cast<uint32_t>(row);
                    sub.slice_pitch = slice;
                    decoded_cursor += uint64_t(slice) * d;
                }
                out.subresources.push_back(sub);
            }
            file_cursor += uint64_t(file_slice) * d;
            w = std::max(1u, w >> 1);
            h = std::max(1u, h >> 1);
            d = std::max(1u, d >> 1);
        }
    }
    out.decoded_size = static_cast<size_t>(decoded_cursor);
    return {};
}

Result decode_dds(const void* data, size_t size, const DdsImage& image, void* destination, size_t destination_size)
{
    if (!data || !destination)
        return fail(Status::InvalidArgument, "no data or no destination");
    if (image.in_place)
        return fail(Status::InvalidArgument, "the description is in place, nothing to decode");
    if (destination_size < image.decoded_size)
        return fail(Status::InvalidArgument, "the destination is smaller than decoded_size");

    const auto* file = static_cast<const uint8_t*>(data);
    auto* out = static_cast<uint8_t*>(destination);
    const auto kind = static_cast<SourceKind>(image.source_kind);
    const uint32_t* palette = nullptr;
    uint32_t palette_storage[256];
    if (kind == SourceKind::Pal8 || kind == SourceKind::A8Pal8)
    {
        if (size < size_t(image.palette_offset) + sizeof(palette_storage))
            return fail(Status::Truncated, "the file ends inside the palette");
        std::memcpy(palette_storage, file + image.palette_offset, sizeof(palette_storage));
        palette = palette_storage;
    }

    for (const Subresource& sub : image.subresources)
    {
        if (sub.file_offset + sub.file_slice_pitch * sub.depth > size)
            return fail(Status::Truncated, "the pixel data ends before the last subresource");
        for (uint32_t z = 0; z < sub.depth; ++z)
        {
            const uint8_t* source_slice = file + sub.file_offset + uint64_t(z) * sub.file_slice_pitch;
            uint8_t* target_slice = out + sub.offset + uint64_t(z) * sub.slice_pitch;
            for (uint32_t y = 0; y < sub.height; ++y)
            {
                if (!detail::legacy_scanline(kind, image.info.format, target_slice + size_t(y) * sub.row_pitch,
                        sub.row_pitch, source_slice + size_t(y) * sub.file_row_pitch, sub.file_row_pitch, palette,
                        image.plan_set_alpha))
                    return fail(Status::Unsupported, "the pixel conversion has no implementation");
            }
        }
    }
    return {};
}

}  // namespace gvk::image
