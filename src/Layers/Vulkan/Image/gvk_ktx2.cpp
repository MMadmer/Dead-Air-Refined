// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The KTX2 reader of the image library (the Khronos Texture 2.0 container): 1D, 2D, cube, volume and array
// textures with their mip chains, described in place in the same form as a DDS file. A file holds the pixels the
// GPU samples as they are: the reader converts nothing and takes no supercompressed file (BasisLZ, Zstandard,
// zlib), because the game's archives compress their entries already. The normative text is
// docs/dead-air/vulkan-native/IMAGES.md, section 6.

#include "gvk_image.h"

#include <algorithm>
#include <cstring>

namespace gvk::image
{
namespace
{
constexpr uint8_t kIdentifier[12] = { 0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n' };
constexpr size_t kHeaderSize = 80;   // identifier, nine 32-bit fields, the index (four 32-bit, two 64-bit fields)
constexpr size_t kLevelSize = 24;    // byteOffset, byteLength, uncompressedByteLength

Result fail(Status status, const char* reason) noexcept
{
    return { status, reason };
}

uint32_t read32(const uint8_t* p) noexcept
{
    uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

uint64_t read64(const uint8_t* p) noexcept
{
    uint64_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// The VkFormat values a file may carry, as the library's DXGI-numbered formats. A Vulkan BC1 without alpha reads
// as BC1: the two differ only in the alpha of a block of the punch-through mode.
Format from_vk_format(uint32_t vk) noexcept
{
    switch (vk)
    {
    case 9: return Format::R8_Unorm;
    case 10: return Format::R8_Snorm;
    case 13: return Format::R8_Uint;
    case 16: return Format::R8G8_Unorm;
    case 17: return Format::R8G8_Snorm;
    case 20: return Format::R8G8_Uint;
    case 37: return Format::R8G8B8A8_Unorm;
    case 38: return Format::R8G8B8A8_Snorm;
    case 41: return Format::R8G8B8A8_Uint;
    case 43: return Format::R8G8B8A8_Unorm_Srgb;
    case 44: return Format::B8G8R8A8_Unorm;
    case 50: return Format::B8G8R8A8_Unorm_Srgb;
    case 64: return Format::R10G10B10A2_Unorm;
    case 70: return Format::R16_Unorm;
    case 76: return Format::R16_Float;
    case 77: return Format::R16G16_Unorm;
    case 83: return Format::R16G16_Float;
    case 91: return Format::R16G16B16A16_Unorm;
    case 97: return Format::R16G16B16A16_Float;
    case 100: return Format::R32_Float;
    case 103: return Format::R32G32_Float;
    case 109: return Format::R32G32B32A32_Float;
    case 122: return Format::R11G11B10_Float;
    case 123: return Format::R9G9B9E5_Sharedexp;
    case 131: case 133: return Format::BC1_Unorm;
    case 132: case 134: return Format::BC1_Unorm_Srgb;
    case 135: return Format::BC2_Unorm;
    case 136: return Format::BC2_Unorm_Srgb;
    case 137: return Format::BC3_Unorm;
    case 138: return Format::BC3_Unorm_Srgb;
    case 139: return Format::BC4_Unorm;
    case 140: return Format::BC4_Snorm;
    case 141: return Format::BC5_Unorm;
    case 142: return Format::BC5_Snorm;
    case 143: return Format::BC6H_Uf16;
    case 144: return Format::BC6H_Sf16;
    case 145: return Format::BC7_Unorm;
    case 146: return Format::BC7_Unorm_Srgb;
    default: return Format::Unknown;
    }
}

uint32_t chain_length(uint32_t width, uint32_t height, uint32_t depth) noexcept
{
    uint32_t largest = std::max({ width, height, depth });
    uint32_t levels = 1;
    while (largest > 1)
    {
        largest >>= 1;
        ++levels;
    }
    return levels;
}
}  // namespace

bool is_ktx2(const void* data, size_t size) noexcept
{
    return data && size >= sizeof kIdentifier && !std::memcmp(data, kIdentifier, sizeof kIdentifier);
}

Result describe_ktx2(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out)
{
    out = {};
    if (!data)
        return fail(Status::InvalidArgument, "no data");
    if (!is_ktx2(data, size))
        return fail(Status::NotDds, "no KTX2 identifier");
    if (size < kHeaderSize)
        return fail(Status::Truncated, "the file is shorter than a KTX2 header");

    const uint8_t* const bytes = static_cast<const uint8_t*>(data);
    const uint32_t vk_format = read32(bytes + 12);
    const uint32_t width = read32(bytes + 20);
    const uint32_t height = read32(bytes + 24);
    const uint32_t depth = read32(bytes + 28);
    const uint32_t layers = std::max(read32(bytes + 32), 1u);
    const uint32_t faces = read32(bytes + 36);
    // No level count asks a reader to make the chain; the file holds the top level alone.
    const uint32_t levels = std::max(read32(bytes + 40), 1u);
    const uint32_t supercompression = read32(bytes + 44);

    if (!vk_format)
        return fail(Status::Unsupported, "a KTX2 file without a Vulkan format (Basis Universal) is not read");
    if (supercompression)
        return fail(Status::Unsupported, "a supercompressed KTX2 file is not read: the archives compress already");
    const Format format = from_vk_format(vk_format);
    if (format == Format::Unknown)
        return fail(Status::Unsupported, "a Vulkan format the library does not take");
    if (!width)
        return fail(Status::BadHeader, "a zero width");
    if (faces != 1 && faces != 6)
        return fail(Status::BadHeader, "a face count other than one or six");
    if (!height && depth)
        return fail(Status::BadHeader, "a depth without a height");
    if (faces == 6 && (depth || width != height))
        return fail(Status::BadHeader, "a cube map that is not square or has a depth");
    if (depth && layers > 1)
        return fail(Status::Unsupported, "an array of volumes");

    // before the product: a layer count near 2^32 would wrap it to a small array
    if (layers > 2048 / faces)
        return fail(Status::TooLarge, "an array or depth beyond what a GPU texture can have");

    DdsInfo info;
    info.format = options.srgb_as_linear ? make_linear(format) : format;
    info.dimension = !height ? Dimension::Tex1D : depth ? Dimension::Tex3D : Dimension::Tex2D;
    info.width = width;
    info.height = std::max(height, 1u);
    info.depth = std::max(depth, 1u);
    info.array_size = layers * faces;
    info.mip_count = levels;
    info.cube = faces == 6;
    if (info.width > 16384 || info.height > 16384 || info.mip_count > 15)
        return fail(Status::TooLarge, "a size beyond what a GPU texture can have");
    if (info.array_size > 2048 || info.depth > 2048)
        return fail(Status::TooLarge, "an array or depth beyond what a GPU texture can have");
    if (levels > chain_length(info.width, info.height, info.depth))
        return fail(Status::BadHeader, "more levels than a chain of the size has");
    if (size < kHeaderSize + size_t(levels) * kLevelSize)
        return fail(Status::Truncated, "the file ends inside the level index");

    // The skip of the top mips, as the DDS reader does it.
    const bool whole = info.cube || (info.dimension == Dimension::Tex3D && !options.skip_volumes);
    const uint32_t skip = whole ? 0 : skipped_mips(options, levels, std::max(info.width, info.height));

    out.info = info;
    out.in_place = true;
    out.first_mip = skip;
    out.kept_mips = levels - skip;
    out.kept_width = std::max(1u, info.width >> skip);
    out.kept_height = std::max(1u, info.height >> skip);
    out.kept_depth = std::max(1u, info.depth >> skip);

    // A level holds every layer and face of it, one after another, each with its slices; the description lists
    // them by layer, then by mip.
    struct Level
    {
        uint64_t offset;
        size_t row;
        size_t slice;
        uint32_t width, height, depth;
    };
    Level chain[16];
    for (uint32_t mip = 0; mip < levels; ++mip)
    {
        const uint8_t* const entry = bytes + kHeaderSize + size_t(mip) * kLevelSize;
        Level& level = chain[mip];
        level.offset = read64(entry);
        const uint64_t length = read64(entry + 8);
        level.width = std::max(1u, info.width >> mip);
        level.height = std::max(1u, info.height >> mip);
        level.depth = std::max(1u, info.depth >> mip);
        if (!compute_pitch(format, level.width, level.height, level.row, level.slice))
            return fail(Status::Unsupported, "a format whose pitch the library cannot compute");
        const uint64_t expected = uint64_t(level.slice) * level.depth * info.array_size;
        if (length != expected)
            return fail(Status::BadHeader, "a level whose length is not its images' size");
        if (level.offset > size || length > size - level.offset)
            return fail(Status::Truncated, "the pixel data ends before the last level");
    }

    out.subresources.reserve(size_t(info.array_size) * out.kept_mips);
    for (uint32_t layer = 0; layer < info.array_size; ++layer)
        for (uint32_t mip = skip; mip < levels; ++mip)
        {
            const Level& level = chain[mip];
            Subresource sub;
            sub.array_layer = info.dimension == Dimension::Tex3D ? 0 : layer;
            sub.mip = mip;
            sub.width = level.width;
            sub.height = level.height;
            sub.depth = level.depth;
            sub.file_offset = level.offset + uint64_t(layer) * level.slice * level.depth;
            sub.file_row_pitch = static_cast<uint32_t>(level.row);
            sub.file_slice_pitch = level.slice;
            sub.offset = sub.file_offset;
            sub.row_pitch = sub.file_row_pitch;
            sub.slice_pitch = sub.file_slice_pitch;
            out.subresources.push_back(sub);
        }
    return {};
}

Result describe_texture(const void* data, size_t size, const DdsReadOptions& options, DdsImage& out)
{
    if (is_ktx2(data, size))
        return describe_ktx2(data, size, options, out);
    return describe_dds(data, size, options, out);
}
}  // namespace gvk::image
