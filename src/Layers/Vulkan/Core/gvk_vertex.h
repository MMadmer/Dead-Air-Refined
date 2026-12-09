// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vertex vocabulary of the engine's formats: declarations, FVF codes, packed colours.
// Written by tools/vulkan_native/gen_gvk.py from names.json; values and layouts are the Windows SDK's.
#pragma once

#include "gvk_types.h"

#include <vector>

namespace gvk
{
enum DeclMethod
{
    DECLMETHOD_DEFAULT = 0,
    DECLMETHOD_UV = 4,
};

enum DeclType
{
    DECLTYPE_FLOAT1 = 0,
    DECLTYPE_FLOAT2 = 1,
    DECLTYPE_FLOAT3 = 2,
    DECLTYPE_FLOAT4 = 3,
    DECLTYPE_COLOR = 4,
    DECLTYPE_UBYTE4 = 5,
    DECLTYPE_SHORT2 = 6,
    DECLTYPE_SHORT4 = 7,
    DECLTYPE_UBYTE4N = 8,
    DECLTYPE_SHORT2N = 9,
    DECLTYPE_SHORT4N = 10,
    DECLTYPE_USHORT2N = 11,
    DECLTYPE_USHORT4N = 12,
    DECLTYPE_UDEC3 = 13,
    DECLTYPE_DEC3N = 14,
    DECLTYPE_FLOAT16_2 = 15,
    DECLTYPE_FLOAT16_4 = 16,
    DECLTYPE_UNUSED = 17,
};

enum DeclUsage
{
    DECLUSAGE_POSITION = 0,
    DECLUSAGE_BLENDWEIGHT = 1,
    DECLUSAGE_BLENDINDICES = 2,
    DECLUSAGE_NORMAL = 3,
    DECLUSAGE_PSIZE = 4,
    DECLUSAGE_TEXCOORD = 5,
    DECLUSAGE_TANGENT = 6,
    DECLUSAGE_BINORMAL = 7,
    DECLUSAGE_TESSFACTOR = 8,
    DECLUSAGE_POSITIONT = 9,
    DECLUSAGE_COLOR = 10,
    DECLUSAGE_FOG = 11,
    DECLUSAGE_DEPTH = 12,
    DECLUSAGE_SAMPLE = 13,
};

enum LegacyFormat
{
    FMT_UNKNOWN = 0,
    FMT_R8G8B8 = 20,
    FMT_A8R8G8B8 = 21,
    FMT_X8R8G8B8 = 22,
    FMT_R5G6B5 = 23,
    FMT_X1R5G5B5 = 24,
    FMT_A1R5G5B5 = 25,
    FMT_A4R4G4B4 = 26,
    FMT_R3G3B2 = 27,
    FMT_A8 = 28,
    FMT_A8R3G3B2 = 29,
    FMT_X4R4G4B4 = 30,
    FMT_A2B10G10R10 = 31,
    FMT_A8B8G8R8 = 32,
    FMT_X8B8G8R8 = 33,
    FMT_G16R16 = 34,
    FMT_A2R10G10B10 = 35,
    FMT_A16B16G16R16 = 36,
    FMT_A8P8 = 40,
    FMT_P8 = 41,
    FMT_L8 = 50,
    FMT_A8L8 = 51,
    FMT_A4L4 = 52,
    FMT_V8U8 = 60,
    FMT_L6V5U5 = 61,
    FMT_X8L8V8U8 = 62,
    FMT_Q8W8V8U8 = 63,
    FMT_V16U16 = 64,
    FMT_A2W10V10U10 = 67,
    FMT_UYVY = 1498831189,
    FMT_R8G8_B8G8 = 1195525970,
    FMT_YUY2 = 844715353,
    FMT_G8R8_G8B8 = 1111970375,
    FMT_DXT1 = 827611204,
    FMT_DXT2 = 844388420,
    FMT_DXT3 = 861165636,
    FMT_DXT4 = 877942852,
    FMT_DXT5 = 894720068,
    FMT_D16_LOCKABLE = 70,
    FMT_D32 = 71,
    FMT_D15S1 = 73,
    FMT_D24S8 = 75,
    FMT_D24X8 = 77,
    FMT_D24X4S4 = 79,
    FMT_D16 = 80,
    FMT_D32F_LOCKABLE = 82,
    FMT_D24FS8 = 83,
    FMT_L16 = 81,
    FMT_INDEX16 = 101,
    FMT_INDEX32 = 102,
    FMT_Q16W16V16U16 = 110,
    FMT_MULTI2_ARGB8 = 827606349,
    FMT_R16F = 111,
    FMT_G16R16F = 112,
    FMT_A16B16G16R16F = 113,
    FMT_R32F = 114,
    FMT_G32R32F = 115,
    FMT_A32B32G32R32F = 116,
    FMT_CxV8U8 = 117,
};

inline constexpr long COLORWRITEENABLE_ALPHA = 8;
inline constexpr long COLORWRITEENABLE_BLUE = 4;
inline constexpr long COLORWRITEENABLE_GREEN = 2;
inline constexpr long COLORWRITEENABLE_RED = 1;
inline constexpr int FVF_DIFFUSE = 0x040;
inline constexpr int FVF_LASTBETA_COLOR = 0x8000;
inline constexpr int FVF_LASTBETA_UBYTE4 = 0x1000;
inline constexpr int FVF_NORMAL = 0x010;
inline constexpr int FVF_POSITION_MASK = 0x400E;
inline constexpr int FVF_PSIZE = 0x020;
inline constexpr int FVF_RESERVED0 = 0x001;
inline constexpr int FVF_RESERVED2 = 0x6000;
inline constexpr int FVF_SPECULAR = 0x080;
inline constexpr int FVF_TEX1 = 0x100;
inline constexpr int FVF_TEX2 = 0x200;
inline constexpr int FVF_TEX3 = 0x300;
inline constexpr int FVF_TEX4 = 0x400;
inline constexpr int FVF_TEX7 = 0x700;
inline constexpr int FVF_TEX8 = 0x800;
inline constexpr int FVF_TEXCOUNT_MASK = 0xf00;
inline constexpr int FVF_TEXCOUNT_SHIFT = 8;
inline constexpr int FVF_TEXTUREFORMAT2 = 0;
inline constexpr int FVF_TEXTUREFORMAT3 = 1;
inline constexpr int FVF_TEXTUREFORMAT4 = 2;
inline constexpr int FVF_XYZ = 0x002;
inline constexpr int FVF_XYZB1 = 0x006;
inline constexpr int FVF_XYZB2 = 0x008;
inline constexpr int FVF_XYZB3 = 0x00a;
inline constexpr int FVF_XYZB4 = 0x00c;
inline constexpr int FVF_XYZB5 = 0x00e;
inline constexpr int FVF_XYZRHW = 0x004;
inline constexpr int FVF_XYZW = 0x4002;
inline constexpr int MAX_DECL_LENGTH = 64;


struct Colorvalue
{
    float r;
    float g;
    float b;
    float a;
};

using Rgba = Colorvalue;

struct VertexElement
{
    WORD Stream;
    WORD Offset;
    BYTE Type;
    BYTE Method;
    BYTE Usage;
    BYTE UsageIndex;
};

// A packed colour as the engine's formats store it (A8R8G8B8).
constexpr DWORD COLOR_ARGB(unsigned a, unsigned r, unsigned g, unsigned b)
{
    return DWORD(((a & 0xff) << 24) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff));
}
constexpr DWORD COLOR_RGBA(unsigned r, unsigned g, unsigned b, unsigned a) { return COLOR_ARGB(a, r, g, b); }

// A format named by four characters, the first in the lowest byte.
constexpr DWORD FourCC(char a, char b, char c, char d)
{
    return DWORD(BYTE(a)) | (DWORD(BYTE(b)) << 8) | (DWORD(BYTE(c)) << 16) | (DWORD(BYTE(d)) << 24);
}

// The element that ends a declaration.
constexpr VertexElement DECL_END() { return {0xFF, 0, DECLTYPE_UNUSED, 0, 0, 0}; }

constexpr DWORD FVF_TEXCOORDSIZE2(DWORD) { return FVF_TEXTUREFORMAT2; }
constexpr DWORD FVF_TEXCOORDSIZE3(DWORD index) { return DWORD(FVF_TEXTUREFORMAT3 << (index * 2 + 16)); }
constexpr DWORD FVF_TEXCOORDSIZE4(DWORD index) { return DWORD(FVF_TEXTUREFORMAT4 << (index * 2 + 16)); }

// The helpers below are ported from FlexibleVertexFormat.h of DirectXMesh (Microsoft, MIT licence).
inline constexpr uint8_t DECL_TYPE_SIZES[] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8};
static_assert(sizeof(DECL_TYPE_SIZES) == DECLTYPE_UNUSED);

// The bytes of one vertex of an FVF code; 0 for a code no vertex has.
constexpr size_t FvfVertexSize(const uint32_t fvfCode) noexcept
{
    if ((fvfCode & ((FVF_RESERVED0 | FVF_RESERVED2) & ~FVF_POSITION_MASK)) != 0)
        return 0;
    const size_t numCoords = (fvfCode & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
    if (numCoords > 8)
        return 0;
    size_t vertexSize = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case 0: break;
    case FVF_XYZ: vertexSize = 3 * sizeof(float); break;
    case FVF_XYZRHW:
    case FVF_XYZB1:
    case FVF_XYZW: vertexSize = 4 * sizeof(float); break;
    case FVF_XYZB2: vertexSize = 5 * sizeof(float); break;
    case FVF_XYZB3: vertexSize = 6 * sizeof(float); break;
    case FVF_XYZB4: vertexSize = 7 * sizeof(float); break;
    case FVF_XYZB5: vertexSize = 8 * sizeof(float); break;
    default: return 0;
    }
    if (fvfCode & FVF_NORMAL)
        vertexSize += 3 * sizeof(float);
    if (fvfCode & FVF_PSIZE)
        vertexSize += sizeof(uint32_t);
    if (fvfCode & FVF_DIFFUSE)
        vertexSize += sizeof(uint32_t);
    if (fvfCode & FVF_SPECULAR)
        vertexSize += sizeof(uint32_t);
    uint32_t textureFormats = fvfCode >> 16u;
    if (textureFormats)
    {
        for (size_t i = 0; i < numCoords; i++)
        {
            switch (textureFormats & 3)
            {
            case 0: vertexSize += 2 * sizeof(float); break;
            case 1: vertexSize += 3 * sizeof(float); break;
            case 2: vertexSize += 4 * sizeof(float); break;
            case 3: vertexSize += 1 * sizeof(float); break;
            }
            textureFormats >>= 2;
        }
    }
    else
        vertexSize += numCoords * (2 * sizeof(float));
    return vertexSize;
}

// The bytes of one vertex of a stream of a declaration (the largest end of its elements).
constexpr size_t DeclVertexSize(const VertexElement* pDecl, const uint32_t stream) noexcept
{
    if (!pDecl || stream >= 16u)
        return 0;
    size_t currentSize = 0;
    size_t count = 0;
    while (pDecl->Stream != 0xFF)
    {
        ++count;
        if (count > MAX_DECL_LENGTH)
            return 0;
        // Generated elements (texture coordinates of the UV method) take no bytes of the stream.
        if ((pDecl->Stream == stream) && (pDecl->Method != DECLMETHOD_UV))
        {
            if (pDecl->Type >= sizeof(DECL_TYPE_SIZES))
                return 0;
            const size_t slotSize = DECL_TYPE_SIZES[pDecl->Type];
            if (currentSize < slotSize + pDecl->Offset)
                currentSize = slotSize + pDecl->Offset;
        }
        ++pDecl;
    }
    return currentSize;
}

// The elements of a declaration before its end marker.
constexpr size_t DeclLength(const VertexElement* pDecl) noexcept
{
    if (!pDecl)
        return 0;
    size_t length = 0;
    while (pDecl->Stream != 0xFF)
    {
        if (length >= MAX_DECL_LENGTH)
            return 0;
        ++pDecl;
        ++length;
    }
    return length;
}

// The declaration of an FVF code, end marker included; false for a code no declaration says.
template <class Vector>
bool DeclFromFvf(uint32_t fvfCode, Vector& decl)
{
    static constexpr size_t s_texCoordSizes[] = {2 * sizeof(float), 3 * sizeof(float), 4 * sizeof(float), sizeof(float)};
    decl.clear();
    if ((fvfCode & ((FVF_RESERVED0 | FVF_RESERVED2) & ~FVF_POSITION_MASK)) != 0)
        return false;
    const uint32_t nTexCoords = (fvfCode & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
    if (nTexCoords > 8)
        return false;
    size_t offset = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case 0: break;
    case FVF_XYZRHW:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT4, DECLMETHOD_DEFAULT, DECLUSAGE_POSITIONT, 0});
        offset = sizeof(float) * 4;
        break;
    case FVF_XYZW:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT4, DECLMETHOD_DEFAULT, DECLUSAGE_POSITION, 0});
        offset = sizeof(float) * 4;
        break;
    default:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT3, DECLMETHOD_DEFAULT, DECLUSAGE_POSITION, 0});
        offset = sizeof(float) * 3;
        break;
    }
    size_t weights = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case FVF_XYZB1: weights = 1; break;
    case FVF_XYZB2: weights = 2; break;
    case FVF_XYZB3: weights = 3; break;
    case FVF_XYZB4: weights = 4; break;
    case FVF_XYZB5: weights = 5; break;
    }
    if (weights > 0)
    {
        if (fvfCode & (FVF_LASTBETA_UBYTE4 | FVF_LASTBETA_COLOR))
        {
            // One weight less: the last is where the indices are.
            if (weights > 1)
            {
                decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(weights - 2),
                    DECLMETHOD_DEFAULT, DECLUSAGE_BLENDWEIGHT, 0});
                offset += sizeof(float) * (weights - 1);
            }
            decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset),
                static_cast<uint8_t>((fvfCode & FVF_LASTBETA_UBYTE4) ? DECLTYPE_UBYTE4 : DECLTYPE_COLOR),
                DECLMETHOD_DEFAULT, DECLUSAGE_BLENDINDICES, 0});
            offset += sizeof(uint32_t);
        }
        else if (weights == 5)
        {
            decl.clear();
            return false;
        }
        else
        {
            decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(weights - 1),
                DECLMETHOD_DEFAULT, DECLUSAGE_BLENDWEIGHT, 0});
            offset += sizeof(float) * (weights - 1);
        }
    }
    if (fvfCode & FVF_NORMAL)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_FLOAT3, DECLMETHOD_DEFAULT, DECLUSAGE_NORMAL, 0});
        offset += sizeof(float) * 3;
    }
    if (fvfCode & FVF_PSIZE)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_FLOAT1, DECLMETHOD_DEFAULT, DECLUSAGE_PSIZE, 0});
        offset += sizeof(float);
    }
    if (fvfCode & FVF_DIFFUSE)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_COLOR, DECLMETHOD_DEFAULT, DECLUSAGE_COLOR, 0});
        offset += sizeof(uint32_t);
    }
    if (fvfCode & FVF_SPECULAR)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_COLOR, DECLMETHOD_DEFAULT, DECLUSAGE_COLOR, 1});
        offset += sizeof(uint32_t);
    }
    for (uint32_t t = 0; t < nTexCoords; ++t)
    {
        const size_t texCoordSize = s_texCoordSizes[(fvfCode >> (16 + t * 2)) & 0x3];
        // DECLTYPE_FLOAT1 is 0, DECLTYPE_FLOAT4 is 3.
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(texCoordSize / sizeof(float) - 1),
            DECLMETHOD_DEFAULT, DECLUSAGE_TEXCOORD, static_cast<uint8_t>(t)});
        offset += texCoordSize;
    }
    decl.emplace_back(VertexElement{0xFF, 0, DECLTYPE_UNUSED, 0, 0, 0});
    return true;
}
} // namespace gvk
