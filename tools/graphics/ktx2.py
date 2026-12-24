# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""KTX2 textures of the game (docs/dead-air/vulkan-native/IMAGES.md, section 6; the maps: docs/dead-air/TEXTURE_MAPS.md).

    python tools/graphics/ktx2.py make <picture> <out.ktx2> --map color|normal|rma|mask [--cutout]
        A PNG, JPEG, TGA or BMP compressed with its whole mip chain: a colour map to BC7 tagged sRGB (--cutout keeps
        the alpha test's coverage at 0.5 in every mip), a normal map to BC5, a roughness-metalness-occlusion-height
        map to BC7, a single-channel mask to BC4. The encoder is texconv (tools/places.py, "asset_tools").
    python tools/graphics/ktx2.py wrap <in.dds> <out.ktx2> [--srgb]
        A DDS file's pixels as they are, in a KTX2 file: BC1-BC5, BC7 and 32-bit RGBA; --srgb tags a colour map's
        format as sRGB (the bytes do not change).
    python tools/graphics/ktx2.py info <file.ktx2>
        What the game reads of a file.

A file is written without supercompression (the game's archives compress their entries), with a basic data format
descriptor and the KTXwriter key, its levels stored from the smallest up as the specification orders them.
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from places import find  # noqa: E402

IDENTIFIER = b'\xabKTX 20\xbb\r\n\x1a\n'
TOOLS = str(find('asset_tools'))
TEXCONV = os.path.join(TOOLS, 'dxtex-build', 'bin', 'texconv.exe')

# VkFormat -> (name, block width, block bytes, colour model, samples, sRGB twin)
# A sample is (bit offset, bit length, channel id, lower, upper); channel 15 is alpha, which stays linear in sRGB.
FULL = 0xFFFFFFFF
FORMATS = {
    37: ('R8G8B8A8_UNORM', 1, 4, 1, [(0, 8, 0, 0, 255), (8, 8, 1, 0, 255), (16, 8, 2, 0, 255), (24, 8, 15, 0, 255)], 43),
    44: ('B8G8R8A8_UNORM', 1, 4, 1, [(0, 8, 2, 0, 255), (8, 8, 1, 0, 255), (16, 8, 0, 0, 255), (24, 8, 15, 0, 255)], 50),
    133: ('BC1_RGBA_UNORM', 4, 8, 128, [(0, 64, 1, 0, FULL)], 134),
    135: ('BC2_UNORM', 4, 16, 129, [(0, 64, 15, 0, FULL), (64, 64, 0, 0, FULL)], 136),
    137: ('BC3_UNORM', 4, 16, 130, [(0, 64, 15, 0, FULL), (64, 64, 0, 0, FULL)], 138),
    139: ('BC4_UNORM', 4, 8, 131, [(0, 64, 0, 0, FULL)], None),
    141: ('BC5_UNORM', 4, 16, 132, [(0, 64, 0, 0, FULL), (64, 64, 1, 0, FULL)], None),
    145: ('BC7_UNORM', 4, 16, 134, [(0, 128, 0, 0, FULL)], 146),
}
SRGB = {twin: linear for linear, (*_, twin) in FORMATS.items() if twin}
NAMES = {**{k: v[0] for k, v in FORMATS.items()},
         **{t: FORMATS[l][0].replace('UNORM', 'SRGB') for t, l in SRGB.items()}}

# DXGI format of a DX10 header, and the FourCC codes of the legacy header -> VkFormat
DXGI = {71: 133, 72: 134, 74: 135, 75: 136, 77: 137, 78: 138, 80: 139, 83: 141, 98: 145, 99: 146,
        28: 37, 29: 43, 87: 44, 91: 50}
FOURCC = {b'DXT1': 133, b'DXT2': 135, b'DXT3': 135, b'DXT4': 137, b'DXT5': 137,
          b'ATI1': 139, b'BC4U': 139, b'ATI2': 141, b'BC5U': 141}

# What texconv makes of each kind of map
MAPS = {
    'color': ('BC7_UNORM', True),
    'normal': ('BC5_UNORM', False),
    'rma': ('BC7_UNORM', False),
    'mask': ('BC4_UNORM', False),
}


class Fail(Exception):
    pass


def base_format(vk):
    return SRGB.get(vk, vk)


def level_size(vk, width, height):
    _, block, size, *_ = FORMATS[base_format(vk)]
    return ((width + block - 1) // block) * ((height + block - 1) // block) * size


def read_dds(path):
    """(VkFormat, width, height, depth, mips, layers, faces, [[level bytes of each layer and face] per mip])."""
    data = open(path, 'rb').read()
    if len(data) < 128 or data[:4] != b'DDS ':
        raise Fail(f'{path}: not a DDS file')
    height, width, _, depth, mips = struct.unpack_from('<5I', data, 12)
    pf_flags, fourcc, bits, rmask, gmask, bmask, amask = struct.unpack_from('<I4s5I', data, 80)
    caps2 = struct.unpack_from('<I', data, 112)[0]
    mips = max(mips, 1)
    layers, faces, offset = 1, 6 if caps2 & 0x200 else 1, 128
    depth = depth if caps2 & 0x200000 and depth > 1 else 1
    if pf_flags & 0x4 and fourcc == b'DX10':
        dxgi, dimension, misc, layers = struct.unpack_from('<4I', data, 128)
        offset = 148
        if dxgi not in DXGI:
            raise Fail(f'{path}: DXGI format {dxgi} is not one this tool wraps')
        vk = DXGI[dxgi]
        faces = 6 if misc & 0x4 else 1
        if dimension == 4:
            layers = 1
        else:
            depth = 1
            if dimension != 3:
                raise Fail(f'{path}: a 1D texture is not wrapped')
    elif pf_flags & 0x4:
        if fourcc not in FOURCC:
            raise Fail(f'{path}: FourCC {fourcc!r} is not one this tool wraps')
        vk = FOURCC[fourcc]
    elif pf_flags & 0x40 and bits == 32 and (rmask, gmask, bmask) == (0xFF0000, 0xFF00, 0xFF):
        vk = 44
        if not (pf_flags & 0x1 and amask == 0xFF000000):
            raise Fail(f'{path}: a 32-bit format without alpha is not wrapped')
    elif pf_flags & 0x40 and bits == 32 and (rmask, gmask, bmask, amask) == (0xFF, 0xFF00, 0xFF0000, 0xFF000000):
        vk = 37
    else:
        raise Fail(f'{path}: a pixel format this tool does not wrap')
    # DDS order: each layer (and face) with its mips; KTX2 order: each mip with its layers and faces. A volume's
    # mip holds its slices in both.
    images = [[] for _ in range(mips)]
    for _ in range(layers * faces):
        for mip in range(mips):
            size = level_size(vk, max(1, width >> mip), max(1, height >> mip)) * max(1, depth >> mip)
            if offset + size > len(data):
                raise Fail(f'{path}: the file ends before its last image')
            images[mip].append(data[offset:offset + size])
            offset += size
    return vk, width, height, depth, mips, layers, faces, images


def dfd(vk):
    _, block, size, model, samples, _ = FORMATS[base_format(vk)]
    srgb = vk in SRGB
    words = [0, 2 | ((24 + 16 * len(samples)) << 16),
             model | (1 << 8) | ((2 if srgb else 1) << 16),
             (block - 1) | ((block - 1) << 8),
             size, 0]
    for offset, length, channel, lower, upper in samples:
        # an sRGB format keeps its alpha linear
        qualifiers = 0x10 if srgb and channel == 15 else 0
        words += [offset | ((length - 1) << 16) | ((channel | qualifiers) << 24), 0, lower, upper]
    body = struct.pack(f'<{len(words)}I', *words)
    return struct.pack('<I', 4 + len(body)) + body


def pad(n, align):
    return (align - n % align) % align


def write_ktx2(path, vk, width, height, depth, layers, faces, images):
    """`images`: per mip from the top, the level's images of each layer and face in order."""
    levels = len(images)
    descriptor = dfd(vk)
    key = b'KTXwriter\0Grizzly tools/graphics/ktx2.py\0'
    kvd = struct.pack('<I', len(key)) + key
    kvd += b'\0' * pad(len(kvd), 4)
    header = 80 + 24 * levels
    dfd_offset = header
    kvd_offset = dfd_offset + len(descriptor)
    cursor = kvd_offset + len(kvd)
    align = FORMATS[base_format(vk)][2]
    placed = {}
    blobs = []
    # the specification stores the smallest level first
    for mip in reversed(range(levels)):
        blob = b''.join(images[mip])
        expected = level_size(vk, max(1, width >> mip), max(1, height >> mip)) * max(1, depth >> mip) * layers * faces
        if len(blob) != expected:
            raise Fail(f'level {mip} holds {len(blob)} bytes, {expected} expected')
        gap = pad(cursor, align)
        blobs.append(b'\0' * gap + blob)
        cursor += gap
        placed[mip] = (cursor, len(blob))
        cursor += len(blob)
    out = bytearray(IDENTIFIER)
    out += struct.pack('<9I', vk, 1, width, height, depth if depth > 1 else 0, layers if layers > 1 else 0, faces,
                       levels, 0)
    out += struct.pack('<4I2Q', dfd_offset, len(descriptor), kvd_offset, len(kvd), 0, 0)
    for mip in range(levels):
        offset, length = placed[mip]
        out += struct.pack('<3Q', offset, length, length)
    out += descriptor + kvd
    for blob in blobs:
        out += blob
    tmp = path + '.part'
    with open(tmp, 'wb') as f:
        f.write(out)
    os.replace(tmp, path)


def wrap(source, target, srgb):
    vk, width, height, depth, mips, layers, faces, images = read_dds(source)
    if srgb:
        twin = FORMATS.get(vk, (None,) * 6)[5]
        if vk in SRGB:
            pass
        elif not twin:
            raise Fail(f'{source}: {NAMES[vk]} has no sRGB form (a normal map or a mask is linear)')
        else:
            vk = twin
    write_ktx2(target, vk, width, height, depth, layers, faces, images)
    return vk, width, height, mips


def make(source, target, kind, cutout):
    if not os.path.isfile(TEXCONV):
        raise Fail(f'texconv is not at {TEXCONV} (tools/local.json, "asset_tools")')
    fmt, colour = MAPS[kind]
    args = [TEXCONV, '-nologo', '-y', '-dx10', '-f', fmt, '-m', '0', '--ignore-srgb']
    if fmt == 'BC7_UNORM':
        args.append('-sepalpha')
    if cutout:
        if kind != 'color':
            raise Fail('--cutout is for a colour map')
        args += ['--keep-coverage', '0.5']
    with tempfile.TemporaryDirectory() as scratch:
        r = subprocess.run(args + ['-o', scratch, source], capture_output=True, text=True)
        produced = os.path.join(scratch, os.path.splitext(os.path.basename(source))[0] + '.dds')
        if r.returncode or not os.path.isfile(produced):
            raise Fail(f'texconv failed for {source}: {(r.stdout + r.stderr)[-400:]}')
        return wrap(produced, target, colour)


def info(path):
    data = open(path, 'rb').read()
    if data[:12] != IDENTIFIER:
        raise Fail(f'{path}: not a KTX2 file')
    vk, _, width, height, depth, layers, faces, levels, scheme = struct.unpack_from('<9I', data, 12)
    print(f'{path}: {NAMES.get(vk, vk)} {width}x{height}' + (f'x{depth}' if depth else '') +
          f', {max(levels, 1)} level(s), {max(layers, 1)} layer(s), {faces} face(s)' +
          (f', supercompression {scheme} (the game reads none)' if scheme else ''))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('make')
    p.add_argument('source')
    p.add_argument('target')
    p.add_argument('--map', required=True, choices=sorted(MAPS))
    p.add_argument('--cutout', action='store_true')
    p = sub.add_parser('wrap')
    p.add_argument('source')
    p.add_argument('target')
    p.add_argument('--srgb', action='store_true')
    p = sub.add_parser('info')
    p.add_argument('source')
    a = parser.parse_args()
    try:
        if a.command == 'info':
            info(a.source)
            return 0
        if a.command == 'make':
            vk, width, height, mips = make(a.source, a.target, a.map, a.cutout)
        else:
            vk, width, height, mips = wrap(a.source, a.target, a.srgb)
        print(f'{a.target}: {NAMES[vk]} {width}x{height}, {mips} level(s)')
        return 0
    except Fail as e:
        print(f'error: {e}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
