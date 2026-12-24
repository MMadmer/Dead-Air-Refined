// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "../fuzz.h"

#include "gvk_image.h"

namespace
{
using namespace gvk::image;

constexpr u32 dxt1 = 0x31545844, dxt5 = 0x35545844;

// What the renderer does with a file: described, every subresource read where it is said to lie.
void read_texture(fuzz::Bytes bytes)
{
    for (const bool strict : {false, true})
    {
        DdsReadOptions options;
        options.permissive = !strict;
        options.no_16bpp = options.force_rgb = strict;
        options.skip_mips = strict;
        DdsImage image;
        if (!describe_texture(bytes.data(), bytes.size(), options, image))
            continue;
        std::vector<u8> decoded;
        fuzz::Bytes pixels = bytes;
        if (!image.in_place)
        {
            decoded.resize(image.decoded_size);
            if (!decode_dds(bytes.data(), bytes.size(), image, decoded.data(), decoded.size()))
                continue;
            pixels = decoded;
        }
        [[maybe_unused]] volatile u8 last = 0;
        for (const Subresource& part : image.subresources)
            if (const u64 size = u64(part.slice_pitch) * part.depth)
                last = pixels[part.offset] ^ pixels.data()[part.offset + size - 1];
    }
}

CMemoryWriter dds(u32 width, u32 height, u32 mips, u32 flags, u32 four_cc, u32 bits, u32 caps2, size_t pixels)
{
    CMemoryWriter file;
    file.w("DDS ", 4);
    for (const u32 word : {124u, 0x21007u, height, width, 0u, caps2 & 0x200000 ? 4u : 0u, mips})
        file.w_u32(word);
    for (int i = 0; i < 11; ++i)
        file.w_u32(0);
    for (const u32 word : {32u, flags, four_cc, bits, bits == 16 ? 0xf800u : 0xff0000u, bits == 16 ? 0x7e0u : 0xff00u,
             bits == 16 ? 0x1fu : 0xffu, bits == 32 ? 0xff000000u : 0u, 0x1000u, caps2, 0u, 0u, 0u})
        file.w_u32(word);
    for (size_t i = 0; i < pixels; ++i)
        file.w_u8(u8(i));
    return file;
}
} // namespace

FUZZ(texture) { read_texture(bytes); }
SEEDS(texture)
{
    seeds.add(dds(8, 8, 4, 4, dxt1, 0, 0, 56));
    seeds.add(dds(4, 4, 1, 4, dxt5, 0, 0xfe00, 96));
    seeds.add(dds(4, 2, 1, 0x40, 0, 24, 0, 24));
    seeds.add(dds(4, 2, 1, 0x40, 0, 16, 0, 16));
    seeds.add(dds(2, 2, 1, 0x41, 0, 32, 0x200000, 64));

    CMemoryWriter ktx;
    ktx.w("\xABKTX 20\xBB\r\n\x1A\n", 12);
    // VK_FORMAT_BC7_UNORM_BLOCK, 8 x 8, two levels
    for (const u32 word : {145u, 1u, 8u, 8u, 0u, 0u, 1u, 2u, 0u, 128u, 44u, 0u, 0u})
        ktx.w_u32(word);
    for (const u64 word : {0ull, 0ull, 192ull, 64ull, 64ull, 176ull, 16ull, 16ull})
        ktx.w_u64(word);
    while (ktx.size() < 256)
        ktx.w_u8(u8(ktx.size()));
    seeds.add(ktx);
}
