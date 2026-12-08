// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Writers: PNG and JPEG over the vendored stb_image_write, TGA and DDS written by hand following the files
// DirectXTex's SaveToTGAMemory and SaveToDDSMemory produce.
#include "gvk_image.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace gvk::image
{
namespace
{
Result fail(Status status, const char* reason) noexcept
{
    return Result{ status, reason };
}

// The 8-bit picture of a view as tightly packed channels: 4 (RGBA), 3 (RGB) or 1 (grey).
struct Packed
{
    int channels = 0;
    std::vector<uint8_t> bytes;
};

bool pack_8bit(const ImageView& source, bool keep_alpha, Packed& out)
{
    if (!source.pixels || !source.width || !source.height)
        return false;
    const bool rgba = source.format == Format::R8G8B8A8_Unorm || source.format == Format::R8G8B8A8_Unorm_Srgb;
    const bool bgra = source.format == Format::B8G8R8A8_Unorm || source.format == Format::B8G8R8A8_Unorm_Srgb;
    const bool bgrx = source.format == Format::B8G8R8X8_Unorm || source.format == Format::B8G8R8X8_Unorm_Srgb;
    const bool grey = source.format == Format::R8_Unorm;
    if (!rgba && !bgra && !bgrx && !grey)
        return false;

    const size_t in_bytes = grey ? 1 : 4;
    if (source.row_pitch < size_t(source.width) * in_bytes)
        return false;
    out.channels = grey ? 1 : ((keep_alpha && !bgrx) ? 4 : 3);
    try
    {
        out.bytes.resize(size_t(source.width) * source.height * out.channels);
    }
    catch (...)
    {
        return false;
    }

    uint8_t* dst = out.bytes.data();
    for (uint32_t y = 0; y < source.height; ++y)
    {
        const uint8_t* src = source.pixels + size_t(y) * source.row_pitch;
        for (uint32_t x = 0; x < source.width; ++x, src += in_bytes)
        {
            if (grey)
            {
                *dst++ = src[0];
                continue;
            }
            *dst++ = bgra || bgrx ? src[2] : src[0];
            *dst++ = src[1];
            *dst++ = bgra || bgrx ? src[0] : src[2];
            if (out.channels == 4)
                *dst++ = src[3];
        }
    }
    return true;
}

void append_to(void* context, void* data, int size)
{
    auto* sink = static_cast<std::vector<uint8_t>*>(context);
    const auto* bytes = static_cast<const uint8_t*>(data);
    sink->insert(sink->end(), bytes, bytes + size);
}

void put16(std::vector<uint8_t>& out, size_t at, uint32_t value) noexcept
{
    out[at] = static_cast<uint8_t>(value);
    out[at + 1] = static_cast<uint8_t>(value >> 8);
}

void put32(std::vector<uint8_t>& out, size_t at, uint32_t value) noexcept
{
    put16(out, at, value);
    put16(out, at + 2, value >> 16);
}

constexpr uint32_t fourcc(char a, char b, char c, char d) noexcept
{
    return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) | (uint32_t(uint8_t(d)) << 24);
}

// DDS_PIXELFORMAT of the old header: size is 32 when set, 0 for "no old header".
struct PixelFormat
{
    uint32_t size = 0;
    uint32_t flags = 0;
    uint32_t four_cc = 0;
    uint32_t bits = 0;
    uint32_t r = 0;
    uint32_t g = 0;
    uint32_t b = 0;
    uint32_t a = 0;
};

constexpr uint32_t k_fourcc = 0x4;
constexpr uint32_t k_rgb = 0x40;
constexpr uint32_t k_rgba = 0x41;
constexpr uint32_t k_luminance = 0x20000;
constexpr uint32_t k_luminance_alpha = 0x20001;
constexpr uint32_t k_alpha = 0x2;
constexpr uint32_t k_bump = 0x80000;

PixelFormat four(uint32_t code) noexcept
{
    return { 32, k_fourcc, code, 0, 0, 0, 0, 0 };
}

PixelFormat masks(uint32_t flags, uint32_t bits, uint32_t r, uint32_t g, uint32_t b, uint32_t a) noexcept
{
    return { 32, flags, 0, bits, r, g, b, a };
}

// The pixel format DirectXTex's EncodeDDSHeader picks: `legacy` is DDS_FLAGS_FORCE_DX9_LEGACY, which adds the
// sRGB and 10-bit formats that the default writes with the DX10 header.
PixelFormat pixel_format_of(Format format, bool premultiplied, bool legacy) noexcept
{
    switch (format)
    {
    case Format::R8G8B8A8_Unorm: return masks(k_rgba, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
    case Format::R16G16_Unorm: return masks(k_rgb, 32, 0x0000ffff, 0xffff0000, 0, 0);
    case Format::R8G8_Unorm: return masks(k_luminance_alpha, 16, 0x00ff, 0, 0, 0xff00);
    case Format::R16_Unorm: return masks(k_luminance, 16, 0xffff, 0, 0, 0);
    case Format::R8_Unorm: return masks(k_luminance, 8, 0xff, 0, 0, 0);
    case Format::A8_Unorm: return masks(k_alpha, 8, 0, 0, 0, 0xff);
    case Format::R8G8_B8G8_Unorm: return four(fourcc('R', 'G', 'B', 'G'));
    case Format::G8R8_G8B8_Unorm: return four(fourcc('G', 'R', 'G', 'B'));
    case Format::BC1_Unorm: return four(fourcc('D', 'X', 'T', '1'));
    case Format::BC2_Unorm: return four(fourcc('D', 'X', 'T', premultiplied ? '2' : '3'));
    case Format::BC3_Unorm: return four(fourcc('D', 'X', 'T', premultiplied ? '4' : '5'));
    case Format::BC4_Snorm: return four(fourcc('B', 'C', '4', 'S'));
    case Format::BC5_Snorm: return four(fourcc('B', 'C', '5', 'S'));
    case Format::B5G6R5_Unorm: return masks(k_rgb, 16, 0xf800, 0x07e0, 0x001f, 0);
    case Format::B5G5R5A1_Unorm: return masks(k_rgba, 16, 0x7c00, 0x03e0, 0x001f, 0x8000);
    case Format::R8G8_Snorm: return masks(k_bump, 16, 0x00ff, 0xff00, 0, 0);
    case Format::R8G8B8A8_Snorm: return masks(k_bump, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
    case Format::R16G16_Snorm: return masks(k_bump, 32, 0x0000ffff, 0xffff0000, 0, 0);
    case Format::B8G8R8A8_Unorm: return masks(k_rgba, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
    case Format::B8G8R8X8_Unorm: return masks(k_rgb, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0);
    case Format::B4G4R4A4_Unorm: return masks(k_rgba, 16, 0x0f00, 0x00f0, 0x000f, 0xf000);
    case Format::YUY2: return four(fourcc('Y', 'U', 'Y', '2'));
    case Format::R32G32B32A32_Float: return four(116);
    case Format::R16G16B16A16_Float: return four(113);
    case Format::R16G16B16A16_Unorm: return four(36);
    case Format::R16G16B16A16_Snorm: return four(110);
    case Format::R32G32_Float: return four(115);
    case Format::R16G16_Float: return four(112);
    case Format::R32_Float: return four(114);
    case Format::R16_Float: return four(111);
    default: break;
    }
    if (!legacy)
        return {};
    switch (format)
    {
    case Format::R10G10B10A2_Unorm: return masks(k_rgba, 32, 0x3ff00000, 0x000ffc00, 0x000003ff, 0xc0000000);
    case Format::R8G8B8A8_Unorm_Srgb: return masks(k_rgba, 32, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
    case Format::BC1_Unorm_Srgb: return four(fourcc('D', 'X', 'T', '1'));
    case Format::BC2_Unorm_Srgb: return four(fourcc('D', 'X', 'T', premultiplied ? '2' : '3'));
    case Format::BC3_Unorm_Srgb: return four(fourcc('D', 'X', 'T', premultiplied ? '4' : '5'));
    case Format::BC4_Unorm: return four(fourcc('A', 'T', 'I', '1'));
    case Format::BC5_Unorm: return four(fourcc('A', 'T', 'I', '2'));
    case Format::B8G8R8A8_Unorm_Srgb: return masks(k_rgba, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
    case Format::B8G8R8X8_Unorm_Srgb: return masks(k_rgb, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0);
    default: return {};
    }
}

// The formats of the old header whose four-character code is the format's own name need the code in the
// default writer too (DXT1 and the like are above); BC4 and BC5 unorm use 'BC4U' and 'BC5U' there.
PixelFormat pixel_format_default(Format format, bool premultiplied) noexcept
{
    PixelFormat found = pixel_format_of(format, premultiplied, false);
    if (found.size)
        return found;
    if (format == Format::BC4_Unorm)
        return four(fourcc('B', 'C', '4', 'U'));
    if (format == Format::BC5_Unorm)
        return four(fourcc('B', 'C', '5', 'U'));
    return found;
}
}  // namespace

Result write_png(const ImageView& source, std::vector<uint8_t>& out)
{
    out.clear();
    Packed packed;
    if (!pack_8bit(source, true, packed))
        return fail(Status::Unsupported, "the format cannot be written as PNG (convert to an 8-bit format first)");
    if (source.width > 0x7fffffff || source.height > 0x7fffffff)
        return fail(Status::TooLarge, "the picture is too large");
    try
    {
        std::vector<uint8_t> bytes;
        const int stride = static_cast<int>(size_t(source.width) * packed.channels);
        if (!stbi_write_png_to_func(append_to, &bytes, static_cast<int>(source.width), static_cast<int>(source.height),
                packed.channels, packed.bytes.data(), stride))
            return fail(Status::Unsupported, "the PNG encoder failed");
        out = std::move(bytes);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }
    return {};
}

Result write_jpeg(const ImageView& source, const JpegOptions& options, std::vector<uint8_t>& out)
{
    out.clear();
    Packed packed;
    if (!pack_8bit(source, false, packed))
        return fail(Status::Unsupported, "the format cannot be written as JPEG (convert to an 8-bit format first)");

    // The encoder subsamples the chroma below a quality of 91, as WIC's 4:2:0 default does, and keeps it
    // above: the pair is chosen through the quality.
    float quality = std::clamp(options.quality, 0.01f, 1.f);
    quality = options.full_chroma ? std::max(quality, 0.91f) : std::min(quality, 0.90f);
    const int stb_quality = std::clamp(static_cast<int>(std::lround(quality * 100.f)), 1, 100);
    try
    {
        std::vector<uint8_t> bytes;
        if (!stbi_write_jpg_to_func(append_to, &bytes, static_cast<int>(source.width), static_cast<int>(source.height),
                packed.channels, packed.bytes.data(), stb_quality))
            return fail(Status::Unsupported, "the JPEG encoder failed");
        out = std::move(bytes);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }
    return {};
}

Result write_tga(const ImageView& source, std::vector<uint8_t>& out)
{
    out.clear();
    if (!source.pixels || !source.width || !source.height)
        return fail(Status::InvalidArgument, "the source picture is not valid");
    if (source.width > UINT16_MAX || source.height > UINT16_MAX)
        return fail(Status::TooLarge, "the picture is too large for TGA");

    uint8_t image_type = 2;
    uint8_t bits = 32;
    uint8_t descriptor = 0x20 | 8;
    enum class Copy { Swizzle, Plain, Drop4th } copy = Copy::Plain;
    switch (source.format)
    {
    case Format::R8G8B8A8_Unorm:
    case Format::R8G8B8A8_Unorm_Srgb: copy = Copy::Swizzle; break;
    case Format::B8G8R8A8_Unorm:
    case Format::B8G8R8A8_Unorm_Srgb: break;
    case Format::B8G8R8X8_Unorm:
    case Format::B8G8R8X8_Unorm_Srgb:
        bits = 24;
        descriptor = 0x20;
        copy = Copy::Drop4th;
        break;
    case Format::R8_Unorm:
    case Format::A8_Unorm:
        image_type = 3;
        bits = 8;
        descriptor = 0x20;
        break;
    case Format::B5G5R5A1_Unorm:
        bits = 16;
        descriptor = 0x20 | 1;
        break;
    default: return fail(Status::Unsupported, "the format cannot be written as TGA");
    }

    const size_t in_bytes = bits == 24 ? 4 : bits / 8;
    const size_t out_bytes = bits / 8;
    if (source.row_pitch < size_t(source.width) * in_bytes)
        return fail(Status::InvalidArgument, "the row pitch is smaller than a row");

    constexpr size_t k_header = 18;
    constexpr size_t k_footer = 26;
    const size_t row = size_t(source.width) * out_bytes;
    try
    {
        out.assign(k_header + row * source.height + k_footer, 0);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }
    out[2] = image_type;
    put16(out, 12, source.width);
    put16(out, 14, source.height);
    out[16] = bits;
    out[17] = descriptor;

    uint8_t* dst = out.data() + k_header;
    for (uint32_t y = 0; y < source.height; ++y)
    {
        const uint8_t* src = source.pixels + size_t(y) * source.row_pitch;
        if (copy == Copy::Plain)
        {
            std::memcpy(dst, src, row);
        }
        else
        {
            for (uint32_t x = 0; x < source.width; ++x)
            {
                if (copy == Copy::Swizzle)
                {
                    dst[x * 4 + 0] = src[x * 4 + 2];
                    dst[x * 4 + 1] = src[x * 4 + 1];
                    dst[x * 4 + 2] = src[x * 4 + 0];
                    dst[x * 4 + 3] = src[x * 4 + 3];
                }
                else
                {
                    std::memcpy(dst + x * 3, src + x * 4, 3);
                }
            }
        }
        dst += row;
    }

    // The TGA 2.0 footer: no extension area, no developer area, the signature.
    static const char k_signature[] = "TRUEVISION-XFILE.";
    std::memcpy(dst + 8, k_signature, sizeof(k_signature));
    return {};
}

Result write_dds(const DdsWriteInfo& info, const std::vector<ImageView>& images, DdsHeaderStyle style,
    std::vector<uint8_t>& out)
{
    out.clear();
    if (!is_valid(info.format) || is_planar_or_video(info.format) || info.format == Format::Unknown)
        return fail(Status::Unsupported, "the format cannot be written");
    if (!info.width || !info.height || !info.depth || !info.array_size || !info.mip_count || info.mip_count > UINT16_MAX)
        return fail(Status::InvalidArgument, "the description has an empty extent or count");
    if (info.dimension == Dimension::Tex3D && (info.array_size != 1 || info.depth > UINT16_MAX || info.cube))
        return fail(Status::InvalidArgument, "a volume has one layer, no cube and a depth within the header");
    if (info.cube && (info.dimension != Dimension::Tex2D || info.array_size % 6 != 0))
        return fail(Status::InvalidArgument, "a cube map is a 2D texture of whole sets of six faces");

    const bool premultiplied = info.alpha_mode == AlphaMode::Premultiplied;
    bool dx10 = style == DdsHeaderStyle::Dx10;
    if (info.array_size > 1 && !(info.cube && info.array_size == 6 && info.dimension == Dimension::Tex2D))
    {
        if (style == DdsHeaderStyle::LegacyOnly)
            return fail(Status::Unsupported, "an array has no old header");
        dx10 = true;
    }
    PixelFormat ddpf;
    if (!dx10)
    {
        ddpf = style == DdsHeaderStyle::LegacyOnly ? pixel_format_of(info.format, premultiplied, true)
                                                    : pixel_format_default(info.format, premultiplied);
        if (!ddpf.size)
        {
            if (style == DdsHeaderStyle::LegacyOnly)
                return fail(Status::Unsupported, "the format has no old header");
            dx10 = true;
        }
    }

    // The subresources in file order, with the extent each must have.
    struct Slot
    {
        uint32_t width;
        uint32_t height;
    };
    std::vector<Slot> slots;
    for (uint32_t item = 0; item < info.array_size; ++item)
    {
        for (uint32_t level = 0; level < info.mip_count; ++level)
        {
            const Slot slot{ std::max(1u, info.width >> level), std::max(1u, info.height >> level) };
            const uint32_t slices = info.dimension == Dimension::Tex3D ? std::max(1u, info.depth >> level) : 1;
            for (uint32_t s = 0; s < slices; ++s)
                slots.push_back(slot);
        }
    }
    if (slots.size() != images.size())
        return fail(Status::InvalidArgument, "the count of pictures does not match the description");

    size_t total = 0;
    std::vector<size_t> rows(slots.size());
    std::vector<size_t> row_bytes(slots.size());
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const ImageView& view = images[i];
        size_t row = 0;
        size_t slice = 0;
        if (!compute_pitch(info.format, slots[i].width, slots[i].height, row, slice))
            return fail(Status::TooLarge, "a subresource is too large");
        if (!view.pixels || view.format != info.format || view.width != slots[i].width || view.height != slots[i].height
            || view.row_pitch < row)
            return fail(Status::InvalidArgument, "a picture does not match its subresource");
        row_bytes[i] = row;
        rows[i] = slice / row;
        total += slice;
    }

    size_t row_pitch = 0;
    size_t slice_pitch = 0;
    if (!compute_pitch(info.format, info.width, info.height, row_pitch, slice_pitch) || slice_pitch > UINT32_MAX)
        return fail(Status::TooLarge, "the top level is too large");

    const size_t header_bytes = 4 + 124 + (dx10 ? 20 : 0);
    try
    {
        out.assign(header_bytes + total, 0);
    }
    catch (...)
    {
        return fail(Status::OutOfMemory, "out of memory");
    }

    put32(out, 0, 0x20534444);
    constexpr size_t h = 4;
    put32(out, h + 0, 124);
    uint32_t flags = 0x1007;
    uint32_t caps = 0x1000;
    uint32_t caps2 = 0;
    flags |= 0x20000;
    if (info.mip_count > 1)
        caps |= 0x8 | 0x400000;
    uint32_t depth = 1;
    if (info.dimension == Dimension::Tex3D)
    {
        flags |= 0x800000;
        caps2 |= 0x200000;
        depth = info.depth;
    }
    else if (info.cube)
    {
        caps |= 0x8;
        caps2 |= 0xfe00;
    }
    if (is_compressed(info.format))
        flags |= 0x80000;
    else
        flags |= 0x8;
    put32(out, h + 4, flags);
    put32(out, h + 8, info.dimension == Dimension::Tex1D ? 1 : info.height);
    put32(out, h + 12, info.width);
    put32(out, h + 16, static_cast<uint32_t>(is_compressed(info.format) ? slice_pitch : row_pitch));
    put32(out, h + 20, depth);
    put32(out, h + 24, info.mip_count);

    constexpr size_t pf = h + 72;
    if (dx10)
    {
        put32(out, pf + 0, 32);
        put32(out, pf + 4, k_fourcc);
        put32(out, pf + 8, fourcc('D', 'X', '1', '0'));
    }
    else
    {
        put32(out, pf + 0, ddpf.size);
        put32(out, pf + 4, ddpf.flags);
        put32(out, pf + 8, ddpf.four_cc);
        put32(out, pf + 12, ddpf.bits);
        put32(out, pf + 16, ddpf.r);
        put32(out, pf + 20, ddpf.g);
        put32(out, pf + 24, ddpf.b);
        put32(out, pf + 28, ddpf.a);
    }
    put32(out, h + 104, caps);
    put32(out, h + 108, caps2);

    if (dx10)
    {
        constexpr size_t ext = h + 124;
        put32(out, ext + 0, static_cast<uint32_t>(info.format));
        put32(out, ext + 4, static_cast<uint32_t>(info.dimension));
        put32(out, ext + 8, info.cube ? 0x4 : 0);
        put32(out, ext + 12, info.cube ? info.array_size / 6 : info.array_size);
    }

    uint8_t* dst = out.data() + header_bytes;
    for (size_t i = 0; i < images.size(); ++i)
    {
        for (size_t y = 0; y < rows[i]; ++y)
        {
            std::memcpy(dst, images[i].pixels + y * images[i].row_pitch, row_bytes[i]);
            dst += row_bytes[i];
        }
    }
    return {};
}

}  // namespace gvk::image
