#include "stdafx.h"
#include "dx11TextureUtils.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace dx11TextureUtils
{
struct TextureFormatPairs
{
    gvk::LegacyFormat m_dx9FMT;
    gvk::Format m_dx11FMT;
};

TextureFormatPairs TextureFormatList[] = {
    {gvk::FMT_UNKNOWN, gvk::FORMAT_UNKNOWN},
    // gvk::FMT_R8G8B8 Not available
    {gvk::FMT_A8R8G8B8, gvk::FORMAT_R8G8B8A8_UNORM}, // Not available
    // gvk::FMT_X8R8G8B8 Not available
    //	TODO: DX11: Remove. Need only for nullrt
    //{ gvk::FMT_R5G6B5,		gvk::FORMAT_B5G6R5_UNORM },		// Not available
    {gvk::FMT_R5G6B5, gvk::FORMAT_R8G8B8A8_UNORM}, // Not available
    // gvk::FMT_X1R5G5B5 Not available
    // gvk::FMT_A1R5G5B5 Not available
    // gvk::FMT_A4R4G4B4 Not available
    // gvk::FMT_R3G3B2 Not available
    // gvk::FMT_A8 gvk::FORMAT_A8_UNORM
    // gvk::FMT_A8R3G3B2 Not available
    // gvk::FMT_X4R4G4B4 Not available
    {gvk::FMT_A2B10G10R10, gvk::FORMAT_R10G10B10A2_UNORM},
    {gvk::FMT_A8B8G8R8, gvk::FORMAT_R8G8B8A8_UNORM}, // & gvk::FORMAT_R8G8B8A8_UNORM_SRGB
    // gvk::FMT_X8B8G8R8 Not available
    {gvk::FMT_G16R16, gvk::FORMAT_R16G16_UNORM},
    // gvk::FMT_A2R10G10B10 Not available
    {gvk::FMT_A16B16G16R16, gvk::FORMAT_R16G16B16A16_UNORM},
    // gvk::FMT_A8P8 Not available
    // gvk::FMT_P8 Not available
    {gvk::FMT_L8, gvk::FORMAT_R8_UNORM}, // Note: Use .r swizzle in shader to duplicate red to other components to get
                                       // D3D9 behavior.
    // gvk::FMT_A8L8 Not available
    // gvk::FMT_A4L4 Not available
    {gvk::FMT_V8U8, gvk::FORMAT_R8G8_SNORM},
    // gvk::FMT_L6V5U5 Not available
    // gvk::FMT_X8L8V8U8 Not available
    {gvk::FMT_Q8W8V8U8, gvk::FORMAT_R8G8B8A8_SNORM}, {gvk::FMT_V16U16, gvk::FORMAT_R16G16_SNORM},
    // D3DFMT_W11V11U10 Not available
    // gvk::FMT_A2W10V10U10 Not available
    // gvk::FMT_UYVY Not available
    // gvk::FMT_R8G8_B8G8 gvk::FORMAT_G8R8_G8B8_UNORM (in DX9 the data was scaled up by 255.0f, but this can be handled in
    // shader code).
    // gvk::FMT_YUY2 Not available
    // gvk::FMT_G8R8_G8B8 gvk::FORMAT_R8G8_B8G8_UNORM (in DX9 the data was scaled up by 255.0f, but this can be handled in
    // shader code).
    // gvk::FMT_DXT1 gvk::FORMAT_BC1_UNORM & gvk::FORMAT_BC1_UNORM_SRGB
    // gvk::FMT_DXT2 gvk::FORMAT_BC1_UNORM & gvk::FORMAT_BC1_UNORM_SRGB Note: DXT1 and DXT2 are the same from an
    // API/hardware
    // perspective... only difference was 'premultiplied alpha', which can be tracked by an application and doesn't need
    // a
    // separate format.
    // gvk::FMT_DXT3 gvk::FORMAT_BC2_UNORM & gvk::FORMAT_BC2_UNORM_SRGB
    // gvk::FMT_DXT4 gvk::FORMAT_BC2_UNORM & gvk::FORMAT_BC2_UNORM_SRGB Note: DXT3 and DXT4 are the same from an
    // API/hardware
    // perspective... only difference was 'premultiplied alpha', which can be tracked by an application and doesn't need
    // a
    // separate format.
    // gvk::FMT_DXT5 gvk::FORMAT_BC3_UNORM & gvk::FORMAT_BC3_UNORM_SRGB
    // gvk::FMT_D32 Not available
    // gvk::FMT_D15S1 Not available
    // gvk::FMT_D24S8 Not available
    {gvk::FMT_D24S8, gvk::FORMAT_D24_UNORM_S8_UINT},
    {gvk::FMT_D24X8, gvk::FORMAT_R24G8_TYPELESS}, // gvk::FORMAT_D24_UNORM_S8_UINT},	// Not available
    // gvk::FMT_D24X4S4 Not available
    { gvk::FMT_D16, gvk::FORMAT_D16_UNORM },
    { gvk::FMT_D16_LOCKABLE, gvk::FORMAT_D16_UNORM },
    { gvk::FMT_D32F_LOCKABLE, gvk::FORMAT_D32_FLOAT },
    { FMT_D32S8X24, gvk::FORMAT_D32_FLOAT_S8X24_UINT},
    // gvk::FMT_D24FS8 Not available
    // D3DFMT_S1D15 Not available
    // D3DFMT_S8D24 gvk::FORMAT_D24_UNORM_S8_UINT
    // D3DFMT_X8D24 Not available
    // D3DFMT_X4S4D24 Not available
    // gvk::FMT_L16 gvk::FORMAT_R16_UNORM Note: Use .r swizzle in shader to duplicate red to other components to get D3D9
    // behavior.
    // gvk::FMT_INDEX16 gvk::FORMAT_R16_UINT
    // gvk::FMT_INDEX32 gvk::FORMAT_R32_UINT
    // gvk::FMT_Q16W16V16U16 gvk::FORMAT_R16G16B16A16_SNORM
    // gvk::FMT_MULTI2_ARGB8 Not available
    // gvk::FMT_R16F gvk::FORMAT_R16_FLOAT
    {gvk::FMT_G16R16F, gvk::FORMAT_R16G16_FLOAT}, {gvk::FMT_A16B16G16R16F, gvk::FORMAT_R16G16B16A16_FLOAT},
    {gvk::FMT_R32F, gvk::FORMAT_R32_FLOAT}, {gvk::FMT_R16F, gvk::FORMAT_R16_FLOAT},
    // Two 32-bit floats: the ripple field's spectral solver keeps its complex scratch and its
    // (height, velocity) state in this - half precision is noise after a few hundred FFT steps.
    {gvk::FMT_G32R32F, gvk::FORMAT_R32G32_FLOAT},
    {gvk::FMT_A32B32G32R32F, gvk::FORMAT_R32G32B32A32_FLOAT},
    // gvk::FMT_CxV8U8 Not available
    // gvk::DECLTYPE_FLOAT1 gvk::FORMAT_R32_FLOAT
    // gvk::DECLTYPE_FLOAT2 gvk::FORMAT_R32G32_FLOAT
    // gvk::DECLTYPE_FLOAT3 gvk::FORMAT_R32G32B32_FLOAT
    // gvk::DECLTYPE_FLOAT4 gvk::FORMAT_R32G32B32A32_FLOAT
    // D3DDECLTYPED3DCOLOR Not available
    // gvk::DECLTYPE_UBYTE4 gvk::FORMAT_R8G8B8A8_UINT Note: Shader gets UINT values, but if Direct3D 9 style integral
    // floats
    // are needed (0.0f, 1.0f... 255.f), UINT can just be converted to float32 in shader.
    // gvk::DECLTYPE_SHORT2 gvk::FORMAT_R16G16_SINT Note: Shader gets SINT values, but if Direct3D 9 style integral floats
    // are
    // needed, SINT can just be converted to float32 in shader.
    // gvk::DECLTYPE_SHORT4 gvk::FORMAT_R16G16B16A16_SINT Note: Shader gets SINT values, but if Direct3D 9 style integral
    // floats are needed, SINT can just be converted to float32 in shader.
    // gvk::DECLTYPE_UBYTE4N gvk::FORMAT_R8G8B8A8_UNORM
    // gvk::DECLTYPE_SHORT2N gvk::FORMAT_R16G16_SNORM
    // gvk::DECLTYPE_SHORT4N gvk::FORMAT_R16G16B16A16_SNORM
    // gvk::DECLTYPE_USHORT2N gvk::FORMAT_R16G16_UNORM
    // gvk::DECLTYPE_USHORT4N gvk::FORMAT_R16G16B16A16_UNORM
    // gvk::DECLTYPE_UDEC3 Not available
    // gvk::DECLTYPE_DEC3N Not available
    // gvk::DECLTYPE_FLOAT16_2 gvk::FORMAT_R16G16_FLOAT
    // gvk::DECLTYPE_FLOAT16_4 gvk::FORMAT_R16G16B16A16_FLOAT
};

gvk::Format ConvertTextureFormat(gvk::LegacyFormat dx9FMT)
{
    int arrayLength = sizeof(TextureFormatList) / sizeof(TextureFormatList[0]);
    for (int i = 0; i < arrayLength; ++i)
    {
        if (TextureFormatList[i].m_dx9FMT == dx9FMT)
            return TextureFormatList[i].m_dx11FMT;
    }

    VERIFY(!"ConvertTextureFormat didn't find appropriate dx11 texture format!");
    return gvk::FORMAT_UNKNOWN;
}

gvk::LegacyFormat ConvertTextureFormat(gvk::Format dx11FMT)
{
    int arrayLength = sizeof(TextureFormatList) / sizeof(TextureFormatList[0]);
    for (int i = 0; i < arrayLength; ++i)
    {
        if (TextureFormatList[i].m_dx11FMT == dx11FMT)
            return TextureFormatList[i].m_dx9FMT;
    }

    VERIFY(!"ConvertTextureFormat didn't find appropriate dx9 texture format!");
    return gvk::FMT_UNKNOWN;
}
} // namespace dx11TextureUtils
} // namespace xray::render::RENDER_NAMESPACE
