// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The DDS reader of the library against DirectXTex: the description of a file and the pixels of every
// subresource, under every option set the engine's loader uses.
#include "check.h"

#include <algorithm>
#include <cstring>
#include <functional>

#include <DDS.h>

using namespace DirectX;
using gvk::image::AlphaMode;
using gvk::image::DdsHeaderStyle;
using gvk::image::DdsImage;
using gvk::image::DdsInfo;
using gvk::image::DdsReadOptions;
using gvk::image::DdsWriteInfo;
using gvk::image::Dimension;
using gvk::image::Format;
using gvk::image::ImageView;
using gvk::image::Result;
using gvk::image::Subresource;
using gvk::image::decode_dds;
using gvk::image::describe_dds;
using gvk::image::format_name;
using gvk::image::is_compressed;
using gvk::image::is_planar_or_video;
using gvk::image::write_dds;

namespace check
{
namespace
{
struct Variant
{
    const char* name;
    DDS_FLAGS flags;
    DdsReadOptions options;
};

std::vector<Variant> variants()
{
    DdsReadOptions strict;
    strict.permissive = false;
    DdsReadOptions no_16bpp;
    no_16bpp.no_16bpp = true;
    DdsReadOptions force_rgb;
    force_rgb.force_rgb = true;
    DdsReadOptions skip;
    skip.skip_mips = 1;
    skip.skip_volumes = true;
    return {
        { "permissive", DDS_FLAGS_PERMISSIVE, DdsReadOptions{} },
        { "strict", DDS_FLAGS_NONE, strict },
        { "no_16bpp", DDS_FLAGS_PERMISSIVE | DDS_FLAGS_NO_16BPP, no_16bpp },
        { "force_rgb", DDS_FLAGS_PERMISSIVE | DDS_FLAGS_FORCE_RGB, force_rgb },
        { "skip1", DDS_FLAGS_PERMISSIVE, skip },
    };
}

bool has_dx10_header(const std::vector<uint8_t>& data)
{
    return data.size() >= 148 && std::memcmp(data.data() + 84, "DX10", 4) == 0;
}

uint32_t rows_of(Format format, uint32_t height)
{
    return is_compressed(format) ? (height + 3) / 4 : height;
}

void compare_one(const DdsCase& item, const Variant& variant, Report& report)
{
    const std::string tag = item.name + " [" + variant.name + "]";
    const uint8_t* bytes = item.data.data();

    TexMetadata meta;
    ScratchImage theirs;
    // The engine's loader rewrites a header size that counts the magic before it calls DirectXTex.
    std::vector<uint8_t> normalised;
    const uint8_t* theirs_bytes = bytes;
    uint32_t header_size = 0;
    if (variant.options.permissive && item.data.size() >= 8 && !std::memcmp(bytes, "DDS ", 4)
        && (std::memcpy(&header_size, bytes + 4, 4), header_size == 128))
    {
        normalised = item.data;
        header_size = 124;
        std::memcpy(normalised.data() + 4, &header_size, 4);
        theirs_bytes = normalised.data();
    }
    const HRESULT hr = LoadFromDDSMemory(theirs_bytes, item.data.size(), variant.flags, &meta, theirs);
    DdsImage mine;
    const Result result = describe_dds(bytes, item.data.size(), variant.options, mine);

    if (FAILED(hr))
    {
        if (!result.ok())
            report.compared("dds.accept", true);
        else if ((variant.options.no_16bpp || variant.options.force_rgb) && has_dx10_header(item.data))
            report.known("dds.accept", tag + ": the library applies the conversion option to a DX10 header too");
        else
            report.compared("dds.accept", false, tag + ": the library accepts a file DirectXTex refuses");
        return;
    }
    if (!result.ok())
    {
        if (is_planar_or_video(to_gvk(meta.format)))
            report.known("dds.accept", tag + ": planar or video format refused");
        else
            report.compared("dds.accept", false, tag + ": refused (" + result.reason + ")");
        return;
    }
    report.compared("dds.accept", true);
    report.formats[format_name(mine.info.format)]++;

    // Description.
    const DdsInfo& info = mine.info;
    const bool volume = meta.dimension == TEX_DIMENSION_TEXTURE3D;
    uint32_t skip = 0;
    if (!meta.IsCubemap() && (!volume || variant.options.skip_volumes))
        skip = std::min<uint32_t>(variant.options.skip_mips, static_cast<uint32_t>(meta.mipLevels) - 1);
    const uint32_t kept_width = std::max<uint32_t>(1, static_cast<uint32_t>(meta.width) >> skip);
    const uint32_t kept_height = std::max<uint32_t>(1, static_cast<uint32_t>(meta.height) >> skip);
    const uint32_t kept_depth = volume ? std::max<uint32_t>(1, static_cast<uint32_t>(meta.depth) >> skip) : 1;

    std::string bad;
    const auto expect = [&](bool same, const char* what) {
        if (!same)
            bad += std::string(bad.empty() ? "" : ", ") + what;
    };
    expect(to_dxgi(info.format) == meta.format, "format");
    expect(static_cast<uint32_t>(info.dimension) == static_cast<uint32_t>(meta.dimension), "dimension");
    expect(info.width == meta.width && info.height == meta.height, "extent");
    expect(info.depth == meta.depth, "depth");
    expect(info.array_size == meta.arraySize, "array size");
    expect(info.mip_count == meta.mipLevels, "mip count");
    expect(info.cube == meta.IsCubemap(), "cube");
    expect(static_cast<uint32_t>(info.alpha_mode) == static_cast<uint32_t>(meta.GetAlphaMode()), "alpha mode");
    expect(info.misc_flags == (meta.miscFlags & ~static_cast<uint32_t>(TEX_MISC_TEXTURECUBE)), "misc flags");
    expect(mine.first_mip == skip && mine.kept_mips == meta.mipLevels - skip, "kept mips");
    expect(mine.kept_width == kept_width && mine.kept_height == kept_height && mine.kept_depth == kept_depth, "kept extent");
    report.compared("dds.description", bad.empty(), tag + ": " + bad);

    // The subresources and their pixels.
    std::vector<uint8_t> decoded;
    const uint8_t* base = bytes;
    size_t base_size = item.data.size();
    if (!mine.in_place)
    {
        decoded.assign(mine.decoded_size, 0);
        const Result done = decode_dds(bytes, item.data.size(), mine, decoded.data(), decoded.size());
        if (!done.ok())
        {
            report.compared("dds.pixels", false, tag + ": decode failed (" + done.reason + ")");
            return;
        }
        base = decoded.data();
        base_size = decoded.size();
    }

    std::string trouble;
    size_t seen = 0;
    for (const Subresource& sub : mine.subresources)
    {
        const uint32_t slices = volume ? sub.depth : 1;
        if (sub.offset + sub.slice_pitch * slices > base_size)
        {
            trouble = "a subresource lies outside its buffer";
            break;
        }
        for (uint32_t k = 0; k < slices && trouble.empty(); ++k)
        {
            const Image* image = theirs.GetImage(sub.mip, volume ? 0 : sub.array_layer, volume ? k : 0);
            ++seen;
            if (!image)
            {
                trouble = "DirectXTex has no such subresource";
                break;
            }
            if (image->width != sub.width || image->height != sub.height || image->rowPitch != sub.row_pitch
                || image->slicePitch != sub.slice_pitch || image->format != to_dxgi(info.format))
            {
                trouble = "geometry of a subresource differs";
                break;
            }
            const uint8_t* mine_row = base + sub.offset + sub.slice_pitch * k;
            const uint32_t rows = rows_of(info.format, sub.height);
            for (uint32_t y = 0; y < rows; ++y)
            {
                if (std::memcmp(mine_row + size_t(y) * sub.row_pitch, image->pixels + size_t(y) * image->rowPitch, sub.row_pitch))
                {
                    trouble = "pixels differ (mip " + std::to_string(sub.mip) + ", layer " + std::to_string(sub.array_layer) + ")";
                    break;
                }
            }
        }
        if (!trouble.empty())
            break;
    }
    const size_t expected_images = volume ? [&] {
        size_t count = 0;
        for (size_t m = skip; m < meta.mipLevels; ++m)
            count += std::max<size_t>(1, meta.depth >> m);
        return count;
    }() : meta.arraySize * (meta.mipLevels - skip);
    if (trouble.empty() && seen != expected_images)
        trouble = "the count of subresources differs";
    report.compared("dds.pixels", trouble.empty(), tag + ": " + trouble);
}

// ---------------------------------------------------------------------------------------------------------
// The made files

void fill_random(ScratchImage& scratch, Random& random)
{
    for (size_t i = 0; i < scratch.GetImageCount(); ++i)
    {
        const Image& image = scratch.GetImages()[i];
        for (size_t b = 0; b < image.slicePitch; ++b)
            image.pixels[b] = static_cast<uint8_t>(random.next());
    }
}

struct Shape
{
    const char* name;
    TEX_DIMENSION dimension;
    size_t width, height, depth, array, mips;
    bool cube;
};

bool make_scratch(DXGI_FORMAT format, const Shape& shape, ScratchImage& out)
{
    HRESULT hr = E_FAIL;
    if (shape.cube)
        hr = out.InitializeCube(format, shape.width, shape.height, shape.array / 6, shape.mips);
    else if (shape.dimension == TEX_DIMENSION_TEXTURE1D)
        hr = out.Initialize1D(format, shape.width, shape.array, shape.mips);
    else if (shape.dimension == TEX_DIMENSION_TEXTURE3D)
        hr = out.Initialize3D(format, shape.width, shape.height, shape.depth, shape.mips);
    else
        hr = out.Initialize2D(format, shape.width, shape.height, shape.array, shape.mips);
    return SUCCEEDED(hr);
}

void add_written(std::vector<DdsCase>& out, const std::string& name, const ScratchImage& scratch, DDS_FLAGS flags)
{
    Blob blob;
    if (FAILED(SaveToDDSMemory(scratch.GetImages(), scratch.GetImageCount(), scratch.GetMetadata(), flags, blob)))
        return;
    DdsCase item;
    item.name = name;
    item.data.assign(static_cast<const uint8_t*>(blob.GetBufferPointer()),
        static_cast<const uint8_t*>(blob.GetBufferPointer()) + blob.GetBufferSize());
    out.push_back(std::move(item));
}

void each_scratch(const std::function<void(const std::string&, ScratchImage&)>& visit)
{
    static const DXGI_FORMAT formats[] = {
        DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
        DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R32G32_FLOAT,
        DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R16G16_FLOAT,
        DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R8G8_UNORM,
        DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R8_UNORM,
        DXGI_FORMAT_A8_UNORM, DXGI_FORMAT_R9G9B9E5_SHAREDEXP, DXGI_FORMAT_R8G8_B8G8_UNORM,
        DXGI_FORMAT_G8R8_G8B8_UNORM, DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, DXGI_FORMAT_BC2_UNORM,
        DXGI_FORMAT_BC2_UNORM_SRGB, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_BC4_UNORM,
        DXGI_FORMAT_BC4_SNORM, DXGI_FORMAT_BC5_UNORM, DXGI_FORMAT_BC5_SNORM, DXGI_FORMAT_BC6H_UF16,
        DXGI_FORMAT_BC6H_SF16, DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_BC7_UNORM_SRGB, DXGI_FORMAT_B5G6R5_UNORM,
        DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM,
        DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM_SRGB, DXGI_FORMAT_B4G4R4A4_UNORM,
        DXGI_FORMAT_YUY2, DXGI_FORMAT_Y210, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R16G16_UINT,
        DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R10G10B10A2_UINT, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT,
        DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_R1_UNORM, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_BC7_TYPELESS,
        DXGI_FORMAT_NV12, DXGI_FORMAT_AYUV, DXGI_FORMAT_P010, DXGI_FORMAT_A4B4G4R4_UNORM,
    };
    static const Shape shapes[] = {
        { "2d64x32", TEX_DIMENSION_TEXTURE2D, 64, 32, 1, 1, 0, false },
        { "2d37x19m3", TEX_DIMENSION_TEXTURE2D, 37, 19, 1, 1, 3, false },
        { "2d1x1", TEX_DIMENSION_TEXTURE2D, 1, 1, 1, 1, 1, false },
        { "2d4x4", TEX_DIMENSION_TEXTURE2D, 4, 4, 1, 1, 0, false },
        { "cube16", TEX_DIMENSION_TEXTURE2D, 16, 16, 1, 6, 0, true },
        { "cube2x8", TEX_DIMENSION_TEXTURE2D, 8, 8, 1, 12, 0, true },
        { "vol16x8x4", TEX_DIMENSION_TEXTURE3D, 16, 8, 4, 1, 0, false },
        { "arr3x16", TEX_DIMENSION_TEXTURE2D, 16, 16, 1, 3, 2, false },
        { "1d33m3", TEX_DIMENSION_TEXTURE1D, 33, 1, 1, 1, 3, false },
    };

    Random random(7);
    for (const DXGI_FORMAT format : formats)
    {
        for (const Shape& shape : shapes)
        {
            ScratchImage scratch;
            if (!make_scratch(format, shape, scratch))
                continue;
            fill_random(scratch, random);
            visit(std::string(format_name(to_gvk(format))) + "/" + shape.name, scratch);
        }
    }
}

void add_written_files(std::vector<DdsCase>& out)
{
    each_scratch([&](const std::string& base, ScratchImage& scratch) {
        add_written(out, base + "/default", scratch, DDS_FLAGS_NONE);
        add_written(out, base + "/dx10", scratch, DDS_FLAGS_FORCE_DX10_EXT);
        add_written(out, base + "/dx9", scratch, DDS_FLAGS_FORCE_DX9_LEGACY);
    });
}

struct Legacy
{
    const char* name;
    DDS_PIXELFORMAT format;
    uint32_t palette;   // bytes of palette after the header
};

void add_legacy_files(std::vector<DdsCase>& out)
{
    static const Legacy items[] = {
        { "R8G8B8", DDSPF_R8G8B8, 0 }, { "R3G3B2", DDSPF_R3G3B2, 0 }, { "A8R3G3B2", DDSPF_A8R3G3B2, 0 },
        { "A4L4", DDSPF_A4L4, 0 }, { "A4R4G4B4", DDSPF_A4R4G4B4, 0 }, { "X4R4G4B4", DDSPF_X4R4G4B4, 0 },
        { "R5G6B5", DDSPF_R5G6B5, 0 }, { "A1R5G5B5", DDSPF_A1R5G5B5, 0 }, { "X1R5G5B5", DDSPF_X1R5G5B5, 0 },
        { "L8", DDSPF_L8, 0 }, { "L16", DDSPF_L16, 0 }, { "A8L8", DDSPF_A8L8, 0 }, { "A8L8_ALT", DDSPF_A8L8_ALT, 0 },
        { "L8_NVTT1", DDSPF_L8_NVTT1, 0 }, { "L16_NVTT1", DDSPF_L16_NVTT1, 0 }, { "A8L8_NVTT1", DDSPF_A8L8_NVTT1, 0 },
        { "A8", DDSPF_A8, 0 }, { "V8U8", DDSPF_V8U8, 0 }, { "Q8W8V8U8", DDSPF_Q8W8V8U8, 0 },
        { "V16U16", DDSPF_V16U16, 0 }, { "L6V5U5", DDSPF_L6V5U5, 0 }, { "X8L8V8U8", DDSPF_X8L8V8U8, 0 },
        { "A2W10V10U10", DDSPF_A2W10V10U10, 0 }, { "A2R10G10B10", DDSPF_A2R10G10B10, 0 },
        { "A2B10G10R10", DDSPF_A2B10G10R10, 0 }, { "X8B8G8R8", DDSPF_X8B8G8R8, 0 }, { "A8B8G8R8", DDSPF_A8B8G8R8, 0 },
        { "A8R8G8B8", DDSPF_A8R8G8B8, 0 }, { "X8R8G8B8", DDSPF_X8R8G8B8, 0 }, { "G16R16", DDSPF_G16R16, 0 },
        { "R32F_rgb", { sizeof(DDS_PIXELFORMAT), DDS_RGB, 0, 32, 0xffffffff, 0, 0, 0 }, 0 },
        { "P8", { sizeof(DDS_PIXELFORMAT), DDS_PAL8, 0, 8, 0, 0, 0, 0 }, 1024 },
        { "A8P8", { sizeof(DDS_PIXELFORMAT), DDS_PAL8A, 0, 16, 0, 0, 0, 0xff00 }, 1024 },
        { "DXT1", DDSPF_DXT1, 0 }, { "DXT2", DDSPF_DXT2, 0 }, { "DXT3", DDSPF_DXT3, 0 }, { "DXT4", DDSPF_DXT4, 0 },
        { "DXT5", DDSPF_DXT5, 0 }, { "BC4U", DDSPF_BC4_UNORM, 0 }, { "BC4S", DDSPF_BC4_SNORM, 0 },
        { "BC5U", DDSPF_BC5_UNORM, 0 }, { "BC5S", DDSPF_BC5_SNORM, 0 },
        { "ATI1", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('A', 'T', 'I', '1'), 0, 0, 0, 0, 0 }, 0 },
        { "ATI2", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('A', 'T', 'I', '2'), 0, 0, 0, 0, 0 }, 0 },
        { "A2XY", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('A', '2', 'X', 'Y'), 0, 0, 0, 0, 0 }, 0 },
        { "RXGB", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('R', 'X', 'G', 'B'), 0, 0, 0, 0, 0 }, 0 },
        { "BC6H", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('B', 'C', '6', 'H'), 0, 0, 0, 0, 0 }, 0 },
        { "BC7L", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('B', 'C', '7', 'L'), 0, 0, 0, 0, 0 }, 0 },
        { "RGBG", DDSPF_R8G8_B8G8, 0 }, { "GRGB", DDSPF_G8R8_G8B8, 0 }, { "YUY2", DDSPF_YUY2, 0 },
        { "UYVY", DDSPF_UYVY, 0 },
        { "F36", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 36, 0, 0, 0, 0, 0 }, 0 },
        { "F110", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 110, 0, 0, 0, 0, 0 }, 0 },
        { "F111", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 111, 0, 0, 0, 0, 0 }, 0 },
        { "F112", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 112, 0, 0, 0, 0, 0 }, 0 },
        { "F113", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 113, 0, 0, 0, 0, 0 }, 0 },
        { "F114", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 114, 0, 0, 0, 0, 0 }, 0 },
        { "F115", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 115, 0, 0, 0, 0, 0 }, 0 },
        { "F116", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 116, 0, 0, 0, 0, 0 }, 0 },
        { "F20", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, 20, 0, 0, 0, 0, 0 }, 0 },
        { "unknown_fourcc", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('Q', 'Q', 'Q', 'Q'), 0, 0, 0, 0, 0 }, 0 },
        { "odd_masks", { sizeof(DDS_PIXELFORMAT), DDS_RGB, 0, 32, 0x00ff0000, 0x000000ff, 0x0000ff00, 0 }, 0 },
        { "dx10_without_ext", { sizeof(DDS_PIXELFORMAT), DDS_FOURCC, MAKEFOURCC('D', 'X', '1', '0'), 0, 0, 0, 0, 0 }, 0 },
    };

    Random random(11);
    for (const Legacy& item : items)
    {
        for (const uint32_t width : { 13u, 4u, 1u })
        {
            const uint32_t height = width == 13 ? 7 : width;
            std::vector<uint8_t> file(4 + sizeof(DDS_HEADER) + item.palette + 4096);
            const uint32_t magic = DDS_MAGIC;
            std::memcpy(file.data(), &magic, 4);
            DDS_HEADER header = {};
            header.size = sizeof(DDS_HEADER);
            header.flags = DDS_HEADER_FLAGS_TEXTURE | DDS_HEADER_FLAGS_MIPMAP;
            header.width = width;
            header.height = height;
            header.mipMapCount = width == 13 ? 3 : 1;
            header.ddspf = item.format;
            header.caps = DDS_SURFACE_FLAGS_TEXTURE | (header.mipMapCount > 1 ? DDS_SURFACE_FLAGS_MIPMAP : 0);
            std::memcpy(file.data() + 4, &header, sizeof(header));
            for (size_t i = 4 + sizeof(DDS_HEADER); i < file.size(); ++i)
                file[i] = static_cast<uint8_t>(random.next());
            out.push_back({ std::string("legacy/") + item.name + "/" + std::to_string(width), std::move(file), false });
        }
    }
}

void add_damaged_files(std::vector<DdsCase>& out)
{
    // Three valid bases: a DX10 BC7 chain, a legacy DXT5 chain and a DX10 cube map.
    std::vector<DdsCase> bases;
    {
        static const Shape chain = { "chain", TEX_DIMENSION_TEXTURE2D, 64, 32, 1, 1, 0, false };
        static const Shape cube = { "cube", TEX_DIMENSION_TEXTURE2D, 16, 16, 1, 6, 0, true };
        Random random(5);
        ScratchImage a, b, c;
        if (make_scratch(DXGI_FORMAT_BC7_UNORM, chain, a))
        {
            fill_random(a, random);
            add_written(bases, "bc7", a, DDS_FLAGS_NONE);
        }
        if (make_scratch(DXGI_FORMAT_BC3_UNORM, chain, b))
        {
            fill_random(b, random);
            add_written(bases, "dxt5", b, DDS_FLAGS_NONE);
        }
        if (make_scratch(DXGI_FORMAT_R8G8B8A8_UNORM, cube, c))
        {
            fill_random(c, random);
            add_written(bases, "cube", c, DDS_FLAGS_FORCE_DX10_EXT);
        }
    }

    Random random(23);
    for (const DdsCase& base : bases)
    {
        const size_t size = base.data.size();
        for (const size_t cut : { size_t(0), size_t(1), size_t(3), size_t(4), size_t(5), size_t(60), size_t(127), size_t(128),
                 size_t(131), size_t(147), size_t(148), size_t(150), size / 2, size - 1, size - 7 })
        {
            if (cut > size)
                continue;
            DdsCase item{ "damaged/" + base.name + "/cut" + std::to_string(cut), base.data, false };
            item.data.resize(cut);
            out.push_back(std::move(item));
        }
        out.push_back({ "damaged/" + base.name + "/extra", [&] {
                            auto data = base.data;
                            data.insert(data.end(), 1000, 0xAB);
                            return data;
                        }(), false });

        // Every header word replaced by an extreme value.
        for (size_t at = 0; at + 4 <= std::min<size_t>(size, 152); at += 4)
        {
            uint32_t original = 0;
            std::memcpy(&original, base.data.data() + at, 4);
            for (const uint32_t value : { 0u, 1u, 2u, 0xffffffffu, 0x80000000u, original + 1, original ^ 0x100u, 24u, 32768u, 100000u })
            {
                DdsCase item{ "damaged/" + base.name + "/word" + std::to_string(at) + "=" + std::to_string(value), base.data, false };
                std::memcpy(item.data.data() + at, &value, 4);
                out.push_back(std::move(item));
            }
        }
        // Random bytes anywhere in the header.
        for (int n = 0; n < 300; ++n)
        {
            DdsCase item{ "damaged/" + base.name + "/random" + std::to_string(n), base.data, false };
            const int changes = 1 + int(random.next() % 3);
            for (int i = 0; i < changes; ++i)
                item.data[random.next() % std::min<size_t>(size, 152)] = static_cast<uint8_t>(random.next());
            out.push_back(std::move(item));
        }
    }
}
}  // namespace

void check_dds_writer(Report& report)
{
    struct Style
    {
        const char* name;
        DDS_FLAGS flags;
        DdsHeaderStyle style;
    };
    static const Style styles[] = {
        { "default", DDS_FLAGS_NONE, DdsHeaderStyle::Default },
        { "dx10", DDS_FLAGS_FORCE_DX10_EXT, DdsHeaderStyle::Dx10 },
        { "dx9", DDS_FLAGS_FORCE_DX9_LEGACY, DdsHeaderStyle::LegacyOnly },
    };

    each_scratch([&](const std::string& name, ScratchImage& scratch) {
        const TexMetadata& meta = scratch.GetMetadata();
        if (is_planar_or_video(to_gvk(meta.format)))
            return;
        for (const bool premultiplied : { false, true })
        {
            if (premultiplied && !(meta.format == DXGI_FORMAT_BC2_UNORM || meta.format == DXGI_FORMAT_BC3_UNORM))
                continue;
            TexMetadata edited = meta;
            if (premultiplied)
                edited.SetAlphaMode(TEX_ALPHA_MODE_PREMULTIPLIED);

            DdsWriteInfo info;
            info.format = to_gvk(edited.format);
            info.dimension = static_cast<Dimension>(edited.dimension);
            info.width = static_cast<uint32_t>(edited.width);
            info.height = static_cast<uint32_t>(edited.height);
            info.depth = static_cast<uint32_t>(edited.depth);
            info.array_size = static_cast<uint32_t>(edited.arraySize);
            info.mip_count = static_cast<uint32_t>(edited.mipLevels);
            info.cube = edited.IsCubemap();
            info.alpha_mode = static_cast<AlphaMode>(edited.GetAlphaMode());
            std::vector<ImageView> views;
            for (size_t i = 0; i < scratch.GetImageCount(); ++i)
            {
                const Image& image = scratch.GetImages()[i];
                views.push_back({ to_gvk(image.format), static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height),
                    image.rowPitch, image.pixels });
            }

            for (const Style& style : styles)
            {
                const std::string tag = "dds.write " + name + "/" + style.name + (premultiplied ? "/pm" : "");
                Blob blob;
                const HRESULT hr = SaveToDDSMemory(scratch.GetImages(), scratch.GetImageCount(), edited, style.flags, blob);
                std::vector<uint8_t> bytes;
                const Result result = write_dds(info, views, style.style, bytes);
                if (FAILED(hr))
                {
                    report.compared("dds.write", !result.ok() ? true : false, result.ok() ? tag + ": written where DirectXTex refuses" : std::string());
                    continue;
                }
                if (!result.ok())
                {
                    report.compared("dds.write", false, tag + ": refused (" + result.reason + ")");
                    continue;
                }
                const bool same = bytes.size() == blob.GetBufferSize()
                    && std::memcmp(bytes.data(), blob.GetBufferPointer(), bytes.size()) == 0;
                report.compared("dds.write", same, tag + ": the bytes differ");
            }
        }
    });
}

void compare_dds(const DdsCase& item, Report& report)
{
    for (const Variant& variant : variants())
        compare_one(item, variant, report);
}

std::vector<DdsCase> synthetic_corpus()
{
    std::vector<DdsCase> out;
    add_written_files(out);
    add_legacy_files(out);
    add_damaged_files(out);
    return out;
}

}  // namespace check
