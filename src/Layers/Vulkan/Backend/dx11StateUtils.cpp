#include "stdafx.h"
#include "dx11StateUtils.h"
#include "Layers/Vulkan/Render/Utils/dxHashHelper.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace dx11StateUtils
{
gvk::FillMode ConvertFillMode(gvk::LegacyFillMode Mode)
{
    switch (Mode)
    {
    case gvk::LEGACY_FILL_WIREFRAME: return gvk::FILL_SOLID;
    case gvk::LEGACY_FILL_SOLID: return gvk::FILL_WIREFRAME;
    default: VERIFY(!"Unexpected fill mode!"); return gvk::FILL_SOLID;
    }
}

gvk::CullMode ConvertCullMode(gvk::LegacyCull Mode)
{
    switch (Mode)
    {
    case gvk::LEGACY_CULL_NONE: return gvk::CULL_NONE;
    case gvk::LEGACY_CULL_CW: return gvk::CULL_FRONT;
    case gvk::LEGACY_CULL_CCW: return gvk::CULL_BACK;
    default: VERIFY(!"Unexpected cull mode!"); return gvk::CULL_NONE;
    }
}

gvk::ComparisonFunc ConvertCmpFunction(gvk::CmpFunc Func)
{
    switch (Func)
    {
    case gvk::CMP_NEVER: return gvk::COMPARISON_NEVER;
    case gvk::CMP_LESS: return gvk::COMPARISON_LESS;
    case gvk::CMP_EQUAL: return gvk::COMPARISON_EQUAL;
    case gvk::CMP_LESSEQUAL: return gvk::COMPARISON_LESS_EQUAL;
    case gvk::CMP_GREATER: return gvk::COMPARISON_GREATER;
    case gvk::CMP_NOTEQUAL: return gvk::COMPARISON_NOT_EQUAL;
    case gvk::CMP_GREATEREQUAL: return gvk::COMPARISON_GREATER_EQUAL;
    case gvk::CMP_ALWAYS: return gvk::COMPARISON_ALWAYS;
    default: VERIFY(!"ConvertCmpFunction can't convert argument!"); return gvk::COMPARISON_ALWAYS;
    }
}

gvk::StencilOp ConvertStencilOp(gvk::LegacyStencilOp Op)
{
    switch (Op)
    {
    case gvk::LEGACY_STENCILOP_KEEP: return gvk::STENCIL_OP_KEEP;
    case gvk::LEGACY_STENCILOP_ZERO: return gvk::STENCIL_OP_ZERO;
    case gvk::LEGACY_STENCILOP_REPLACE: return gvk::STENCIL_OP_REPLACE;
    case gvk::LEGACY_STENCILOP_INCRSAT: return gvk::STENCIL_OP_INCR_SAT;
    case gvk::LEGACY_STENCILOP_DECRSAT: return gvk::STENCIL_OP_DECR_SAT;
    case gvk::LEGACY_STENCILOP_INVERT: return gvk::STENCIL_OP_INVERT;
    case gvk::LEGACY_STENCILOP_INCR: return gvk::STENCIL_OP_INCR;
    case gvk::LEGACY_STENCILOP_DECR: return gvk::STENCIL_OP_DECR;
    default: VERIFY(!"ConvertStencilOp can't convert argument!"); return gvk::STENCIL_OP_KEEP;
    }
}

gvk::Blend ConvertBlendArg(gvk::LegacyBlend Arg)
{
    switch (Arg)
    {
    case gvk::LEGACY_BLEND_ZERO: return gvk::BLEND_ZERO;
    case gvk::LEGACY_BLEND_ONE: return gvk::BLEND_ONE;
    case gvk::LEGACY_BLEND_SRCCOLOR: return gvk::BLEND_SRC_COLOR;
    case gvk::LEGACY_BLEND_INVSRCCOLOR: return gvk::BLEND_INV_SRC_COLOR;
    case gvk::LEGACY_BLEND_SRCALPHA: return gvk::BLEND_SRC_ALPHA;
    case gvk::LEGACY_BLEND_INVSRCALPHA: return gvk::BLEND_INV_SRC_ALPHA;
    case gvk::LEGACY_BLEND_DESTALPHA: return gvk::BLEND_DEST_ALPHA;
    case gvk::LEGACY_BLEND_INVDESTALPHA: return gvk::BLEND_INV_DEST_ALPHA;
    case gvk::LEGACY_BLEND_DESTCOLOR: return gvk::BLEND_DEST_COLOR;
    case gvk::LEGACY_BLEND_INVDESTCOLOR: return gvk::BLEND_INV_DEST_COLOR;
    case gvk::LEGACY_BLEND_SRCALPHASAT:
        return gvk::BLEND_SRC_ALPHA_SAT;
    // case gvk::LEGACY_BLEND_BOTHSRCALPHA:
    //	return ;
    // case gvk::LEGACY_BLEND_BOTHINVSRCALPHA:
    //	return ;
    case gvk::LEGACY_BLEND_BLENDFACTOR: return gvk::BLEND_BLEND_FACTOR;
    case gvk::LEGACY_BLEND_INVBLENDFACTOR: return gvk::BLEND_INV_BLEND_FACTOR;
    case gvk::LEGACY_BLEND_SRCCOLOR2: return gvk::BLEND_SRC1_COLOR;
    case gvk::LEGACY_BLEND_INVSRCCOLOR2: return gvk::BLEND_INV_SRC1_COLOR;
    default: VERIFY(!"ConvertBlendArg can't convert argument!"); return gvk::BLEND_ONE;
    }
}

gvk::BlendOp ConvertBlendOp(gvk::LegacyBlendOp Op)
{
    switch (Op)
    {
    case gvk::LEGACY_BLENDOP_ADD: return gvk::BLEND_OP_ADD;
    case gvk::LEGACY_BLENDOP_SUBTRACT: return gvk::BLEND_OP_SUBTRACT;
    case gvk::LEGACY_BLENDOP_REVSUBTRACT: return gvk::BLEND_OP_REV_SUBTRACT;
    case gvk::LEGACY_BLENDOP_MIN: return gvk::BLEND_OP_MIN;
    case gvk::LEGACY_BLENDOP_MAX: return gvk::BLEND_OP_MAX;
    default: VERIFY(!"ConvertBlendOp can't convert argument!"); return gvk::BLEND_OP_ADD;
    }
}

gvk::TextureAddressMode ConvertTextureAddressMode(gvk::TextureAddress Mode)
{
    switch (Mode)
    {
    case gvk::TADDRESS_WRAP: return gvk::TEXTURE_ADDRESS_WRAP;
    case gvk::TADDRESS_MIRROR: return gvk::TEXTURE_ADDRESS_MIRROR;
    case gvk::TADDRESS_CLAMP: return gvk::TEXTURE_ADDRESS_CLAMP;
    case gvk::TADDRESS_BORDER: return gvk::TEXTURE_ADDRESS_BORDER;
    case gvk::TADDRESS_MIRRORONCE: return gvk::TEXTURE_ADDRESS_MIRROR_ONCE;
    default: VERIFY(!"ConvertTextureAddressMode can't convert argument!"); return gvk::TEXTURE_ADDRESS_CLAMP;
    }
}

void ResetDescription(gvk::RasterizerDesc& desc)
{
    ZeroMemory(&desc, sizeof(desc));
    desc.FillMode = gvk::FILL_SOLID;
    desc.CullMode = gvk::CULL_BACK;
    desc.FrontCounterClockwise = FALSE;
    desc.DepthBias = 0;
    desc.DepthBiasClamp = 0.0f;
    desc.SlopeScaledDepthBias = 0.0f;
    desc.DepthClipEnable = TRUE;
    desc.ScissorEnable = FALSE;
    if (RImplementation.o.msaa)
        desc.MultisampleEnable = TRUE;
    else
        desc.MultisampleEnable = FALSE;
    desc.AntialiasedLineEnable = FALSE;
}

void ResetDescription(gvk::DepthStencilDesc& desc)
{
    ZeroMemory(&desc, sizeof(desc));
    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = gvk::DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = gvk::COMPARISON_LESS;
    desc.StencilEnable = TRUE;
    if (!RImplementation.o.msaa)
    {
        desc.StencilReadMask = 0xFF;
        desc.StencilWriteMask = 0xFF;
    }
    else
    {
        desc.StencilReadMask = 0x7F;
        desc.StencilWriteMask = 0x7F;
    }

    desc.FrontFace.StencilFailOp = gvk::STENCIL_OP_KEEP;
    desc.FrontFace.StencilDepthFailOp = gvk::STENCIL_OP_KEEP;
    desc.FrontFace.StencilPassOp = gvk::STENCIL_OP_KEEP;
    desc.FrontFace.StencilFunc = gvk::COMPARISON_ALWAYS;

    desc.BackFace.StencilFailOp = gvk::STENCIL_OP_KEEP;
    desc.BackFace.StencilDepthFailOp = gvk::STENCIL_OP_KEEP;
    desc.BackFace.StencilPassOp = gvk::STENCIL_OP_KEEP;
    desc.BackFace.StencilFunc = gvk::COMPARISON_ALWAYS;
}

void ResetDescription(gvk::BlendDesc& desc)
{
    ZeroMemory(&desc, sizeof(desc));

    desc.AlphaToCoverageEnable = FALSE;
    desc.IndependentBlendEnable = FALSE;

    for (int i = 0; i < 8; ++i)
    {
        desc.RenderTarget[i].SrcBlend = gvk::BLEND_ONE;
        desc.RenderTarget[i].DestBlend = gvk::BLEND_ZERO;
        desc.RenderTarget[i].BlendOp = gvk::BLEND_OP_ADD;
        desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_ONE;
        desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_ZERO;
        desc.RenderTarget[i].BlendOpAlpha = gvk::BLEND_OP_ADD;
        desc.RenderTarget[i].BlendEnable = FALSE;
        desc.RenderTarget[i].RenderTargetWriteMask = gvk::COLOR_WRITE_ENABLE_ALL;
    }
}

void ResetDescription(gvk::SamplerDesc& desc)
{
    ZeroMemory(&desc, sizeof(desc));

    desc.Filter = gvk::FILTER_MIN_MAG_MIP_LINEAR;
    desc.AddressU = gvk::TEXTURE_ADDRESS_CLAMP;
    desc.AddressV = gvk::TEXTURE_ADDRESS_CLAMP;
    desc.AddressW = gvk::TEXTURE_ADDRESS_CLAMP;
    desc.MipLODBias = 0;
    desc.MaxAnisotropy = 1;
    desc.ComparisonFunc = gvk::COMPARISON_NEVER;
    desc.BorderColor[0] = 1.0f;
    desc.BorderColor[1] = 1.0f;
    desc.BorderColor[2] = 1.0f;
    desc.BorderColor[3] = 1.0f;
    desc.MinLOD = -FLT_MAX;
    desc.MaxLOD = FLT_MAX;
}

bool operator==(const gvk::RasterizerDesc& desc1, const gvk::RasterizerDesc& desc2)
{
    if (desc1.FillMode != desc2.FillMode)
        return false;
    if (desc1.CullMode != desc2.CullMode)
        return false;
    if (desc1.FrontCounterClockwise != desc2.FrontCounterClockwise)
        return false;
    if (desc1.DepthBias != desc2.DepthBias)
        return false;
    if (desc1.DepthBiasClamp != desc2.DepthBiasClamp)
        return false;
    if (desc1.SlopeScaledDepthBias != desc2.SlopeScaledDepthBias)
        return false;
    if (desc1.DepthClipEnable != desc2.DepthClipEnable)
        return false;
    if (desc1.ScissorEnable != desc2.ScissorEnable)
        return false;
    if (desc1.MultisampleEnable != desc2.MultisampleEnable)
        return false;
    if (desc1.AntialiasedLineEnable != desc2.AntialiasedLineEnable)
        return false;

    return true;
}

bool operator==(const gvk::DepthStencilDesc& desc1, const gvk::DepthStencilDesc& desc2)
{
    if (desc1.DepthEnable != desc2.DepthEnable)
        return false;

    if (desc1.DepthEnable)
    {
        if (desc1.DepthWriteMask != desc2.DepthWriteMask)
            return false;
        if (desc1.DepthFunc != desc2.DepthFunc)
            return false;
    }

    if (desc1.StencilEnable != desc2.StencilEnable)
        return false;

    if (desc1.StencilEnable)
    {
        if (desc1.StencilReadMask != desc2.StencilReadMask)
            return false;
        if (desc1.StencilWriteMask != desc2.StencilWriteMask)
            return false;

        if (desc1.FrontFace.StencilFailOp != desc2.FrontFace.StencilFailOp)
            return false;
        if (desc1.FrontFace.StencilDepthFailOp != desc2.FrontFace.StencilDepthFailOp)
            return false;
        if (desc1.FrontFace.StencilPassOp != desc2.FrontFace.StencilPassOp)
            return false;
        if (desc1.FrontFace.StencilFunc != desc2.FrontFace.StencilFunc)
            return false;

        if (desc1.BackFace.StencilFailOp != desc2.BackFace.StencilFailOp)
            return false;
        if (desc1.BackFace.StencilDepthFailOp != desc2.BackFace.StencilDepthFailOp)
            return false;
        if (desc1.BackFace.StencilPassOp != desc2.BackFace.StencilPassOp)
            return false;
        if (desc1.BackFace.StencilFunc != desc2.BackFace.StencilFunc)
            return false;
    }

    return true;
}

bool operator==(const gvk::BlendDesc& desc1, const gvk::BlendDesc& desc2)
{
    if (desc1.AlphaToCoverageEnable != desc2.AlphaToCoverageEnable)
        return false;
    if (desc1.IndependentBlendEnable != desc2.IndependentBlendEnable)
        return false;

    for (int i = 0; i < 4 /*8*/ /*It's quick fix for dx11 port because of mispatch of desc*/; ++i)
    {
        if (desc1.RenderTarget[i].SrcBlend != desc2.RenderTarget[i].SrcBlend)
            return false;
        if (desc1.RenderTarget[i].DestBlend != desc2.RenderTarget[i].DestBlend)
            return false;
        if (desc1.RenderTarget[i].BlendOp != desc2.RenderTarget[i].BlendOp)
            return false;
        if (desc1.RenderTarget[i].SrcBlendAlpha != desc2.RenderTarget[i].SrcBlendAlpha)
            return false;
        if (desc1.RenderTarget[i].DestBlendAlpha != desc2.RenderTarget[i].DestBlendAlpha)
            return false;
        if (desc1.RenderTarget[i].BlendOpAlpha != desc2.RenderTarget[i].BlendOpAlpha)
            return false;
        if (desc1.RenderTarget[i].BlendEnable != desc2.RenderTarget[i].BlendEnable)
            return false;
        if (desc1.RenderTarget[i].RenderTargetWriteMask != desc2.RenderTarget[i].RenderTargetWriteMask)
            return false;
    }

    return true;
}

bool operator==(const gvk::SamplerDesc& desc1, const gvk::SamplerDesc& desc2)
{
    if (desc1.Filter != desc2.Filter)
        return false;
    if (desc1.AddressU != desc2.AddressU)
        return false;
    if (desc1.AddressV != desc2.AddressV)
        return false;
    if (desc1.AddressW != desc2.AddressW)
        return false;
    //  RZ
    //  if (desc1.MipLODBias != desc2.MipLODBias)
    //    return false;
    //	Ignore anisotropy since it's set up automatically by the manager
    //	if( desc1.MaxAnisotropy != desc2.MaxAnisotropy) return false;
    if (desc1.ComparisonFunc != desc2.ComparisonFunc)
        return false;
    if (desc1.BorderColor[0] != desc2.BorderColor[0])
        return false;
    if (desc1.BorderColor[1] != desc2.BorderColor[1])
        return false;
    if (desc1.BorderColor[2] != desc2.BorderColor[2])
        return false;
    if (desc1.BorderColor[3] != desc2.BorderColor[3])
        return false;
    if (desc1.MinLOD != desc2.MinLOD)
        return false;
    if (desc1.MaxLOD != desc2.MaxLOD)
        return false;

    return true;
}

u32 GetHash(const gvk::RasterizerDesc& desc)
{
    dxHashHelper Hash;

    Hash.AddData(&desc.FillMode, sizeof(desc.FillMode));
    Hash.AddData(&desc.CullMode, sizeof(desc.CullMode));
    Hash.AddData(&desc.FrontCounterClockwise, sizeof(desc.FrontCounterClockwise));
    Hash.AddData(&desc.DepthBias, sizeof(desc.DepthBias));
    Hash.AddData(&desc.DepthBiasClamp, sizeof(desc.DepthBiasClamp));
    Hash.AddData(&desc.SlopeScaledDepthBias, sizeof(desc.SlopeScaledDepthBias));
    Hash.AddData(&desc.DepthClipEnable, sizeof(desc.DepthClipEnable));
    Hash.AddData(&desc.ScissorEnable, sizeof(desc.ScissorEnable));
    Hash.AddData(&desc.MultisampleEnable, sizeof(desc.MultisampleEnable));
    Hash.AddData(&desc.AntialiasedLineEnable, sizeof(desc.AntialiasedLineEnable));

    return Hash.GetHash();
}

u32 GetHash(const gvk::DepthStencilDesc& desc)
{
    dxHashHelper Hash;

    Hash.AddData(&desc.DepthEnable, sizeof(desc.DepthEnable));
    Hash.AddData(&desc.DepthWriteMask, sizeof(desc.DepthWriteMask));
    Hash.AddData(&desc.DepthFunc, sizeof(desc.DepthFunc));
    Hash.AddData(&desc.StencilEnable, sizeof(desc.StencilEnable));
    Hash.AddData(&desc.StencilReadMask, sizeof(desc.StencilReadMask));
    Hash.AddData(&desc.StencilWriteMask, sizeof(desc.StencilWriteMask));

    Hash.AddData(&desc.FrontFace.StencilFailOp, sizeof(desc.FrontFace.StencilFailOp));
    Hash.AddData(&desc.FrontFace.StencilDepthFailOp, sizeof(desc.FrontFace.StencilDepthFailOp));
    Hash.AddData(&desc.FrontFace.StencilPassOp, sizeof(desc.FrontFace.StencilPassOp));
    Hash.AddData(&desc.FrontFace.StencilFunc, sizeof(desc.FrontFace.StencilFunc));

    Hash.AddData(&desc.BackFace.StencilFailOp, sizeof(desc.BackFace.StencilFailOp));
    Hash.AddData(&desc.BackFace.StencilDepthFailOp, sizeof(desc.BackFace.StencilDepthFailOp));
    Hash.AddData(&desc.BackFace.StencilPassOp, sizeof(desc.BackFace.StencilPassOp));
    Hash.AddData(&desc.BackFace.StencilFunc, sizeof(desc.BackFace.StencilFunc));

    return Hash.GetHash();
}

u32 GetHash(const gvk::BlendDesc& desc)
{
    dxHashHelper Hash;

    Hash.AddData(&desc.AlphaToCoverageEnable, sizeof(desc.AlphaToCoverageEnable));
    Hash.AddData(&desc.IndependentBlendEnable, sizeof(desc.IndependentBlendEnable));

    for (int i = 0; i < 8; ++i)
    {
        Hash.AddData(&desc.RenderTarget[i].SrcBlend, sizeof(desc.RenderTarget[i].SrcBlend));
        Hash.AddData(&desc.RenderTarget[i].DestBlend, sizeof(desc.RenderTarget[i].DestBlend));
        Hash.AddData(&desc.RenderTarget[i].BlendOp, sizeof(desc.RenderTarget[i].BlendOp));
        Hash.AddData(&desc.RenderTarget[i].SrcBlendAlpha, sizeof(desc.RenderTarget[i].SrcBlendAlpha));
        Hash.AddData(&desc.RenderTarget[i].DestBlendAlpha, sizeof(desc.RenderTarget[i].DestBlendAlpha));
        Hash.AddData(&desc.RenderTarget[i].BlendOpAlpha, sizeof(desc.RenderTarget[i].BlendOpAlpha));
        Hash.AddData(&desc.RenderTarget[i].BlendEnable, sizeof(desc.RenderTarget[i].BlendEnable));
        Hash.AddData(&desc.RenderTarget[i].RenderTargetWriteMask, sizeof(desc.RenderTarget[i].RenderTargetWriteMask));
    }

    return Hash.GetHash();
}

u32 GetHash(const gvk::SamplerDesc& desc)
{
    dxHashHelper Hash;

    Hash.AddData(&desc.Filter, sizeof(desc.Filter));
    Hash.AddData(&desc.AddressU, sizeof(desc.AddressU));
    Hash.AddData(&desc.AddressV, sizeof(desc.AddressV));
    Hash.AddData(&desc.AddressW, sizeof(desc.AddressW));
    //  RZ
    //  Hash.AddData(&desc.MipLODBias, sizeof(desc.MipLODBias));
    //	Ignore anisotropy since it's set up automatically by the manager
    //	Hash.AddData( &desc.MaxAnisotropy, sizeof(desc.MaxAnisotropy) );
    Hash.AddData(&desc.ComparisonFunc, sizeof(desc.ComparisonFunc));
    Hash.AddData(&desc.BorderColor[0], sizeof(desc.BorderColor[0]));
    Hash.AddData(&desc.BorderColor[1], sizeof(desc.BorderColor[1]));
    Hash.AddData(&desc.BorderColor[2], sizeof(desc.BorderColor[2]));
    Hash.AddData(&desc.BorderColor[3], sizeof(desc.BorderColor[3]));
    Hash.AddData(&desc.MinLOD, sizeof(desc.MinLOD));
    Hash.AddData(&desc.MaxLOD, sizeof(desc.MaxLOD));

    return Hash.GetHash();
}

void ValidateState(gvk::RasterizerDesc& desc) {}
void ValidateState(gvk::DepthStencilDesc& desc)
{
    VERIFY((desc.DepthEnable == 0) || (desc.DepthEnable == 1));
    VERIFY((desc.StencilEnable == 0) || (desc.StencilEnable == 1));

    if (!desc.DepthEnable)
    {
        desc.DepthWriteMask = gvk::DEPTH_WRITE_MASK_ALL;
        desc.DepthFunc = gvk::COMPARISON_LESS;
    }

    if (!desc.StencilEnable)
    {
        desc.StencilReadMask = 0xFF;
        desc.StencilWriteMask = 0xFF;

        desc.FrontFace.StencilFailOp = gvk::STENCIL_OP_KEEP;
        desc.FrontFace.StencilDepthFailOp = gvk::STENCIL_OP_KEEP;
        desc.FrontFace.StencilPassOp = gvk::STENCIL_OP_KEEP;
        desc.FrontFace.StencilFunc = gvk::COMPARISON_ALWAYS;

        desc.BackFace.StencilFailOp = gvk::STENCIL_OP_KEEP;
        desc.BackFace.StencilDepthFailOp = gvk::STENCIL_OP_KEEP;
        desc.BackFace.StencilPassOp = gvk::STENCIL_OP_KEEP;
        desc.BackFace.StencilFunc = gvk::COMPARISON_ALWAYS;
    }
}

void ValidateState(gvk::BlendDesc& desc)
{
    BOOL bBlendEnable = FALSE;

    for (int i = 0; i < 8; ++i)
    {
        VERIFY((desc.RenderTarget[i].BlendEnable == 0) || (desc.RenderTarget[i].BlendEnable == 1));
        bBlendEnable |= desc.RenderTarget[i].BlendEnable;
    }

    for (int i = 0; i < 8; ++i)
    {
        if (!bBlendEnable)
        {
            desc.RenderTarget[i].SrcBlend = gvk::BLEND_ONE;
            desc.RenderTarget[i].DestBlend = gvk::BLEND_ZERO;
            desc.RenderTarget[i].BlendOp = gvk::BLEND_OP_ADD;
            desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_ONE;
            desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_ZERO;
            desc.RenderTarget[i].BlendOpAlpha = gvk::BLEND_OP_ADD;
        }
        else
        {
            switch (desc.RenderTarget[i].SrcBlendAlpha)
            {
            case gvk::BLEND_SRC_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_SRC_ALPHA; break;
            case gvk::BLEND_INV_SRC_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_INV_SRC_ALPHA; break;
            case gvk::BLEND_DEST_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_DEST_ALPHA; break;
            case gvk::BLEND_INV_DEST_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_INV_DEST_ALPHA; break;
            case gvk::BLEND_SRC1_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_SRC1_ALPHA; break;
            case gvk::BLEND_INV_SRC1_COLOR: desc.RenderTarget[i].SrcBlendAlpha = gvk::BLEND_INV_SRC1_ALPHA; break;
            }

            switch (desc.RenderTarget[i].DestBlendAlpha)
            {
            case gvk::BLEND_SRC_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_SRC_ALPHA; break;
            case gvk::BLEND_INV_SRC_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_INV_SRC_ALPHA; break;
            case gvk::BLEND_DEST_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_DEST_ALPHA; break;
            case gvk::BLEND_INV_DEST_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_INV_DEST_ALPHA; break;
            case gvk::BLEND_SRC1_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_SRC1_ALPHA; break;
            case gvk::BLEND_INV_SRC1_COLOR: desc.RenderTarget[i].DestBlendAlpha = gvk::BLEND_INV_SRC1_ALPHA; break;
            }
        }
    }
}

void ValidateState(gvk::SamplerDesc& desc)
{
    if ((desc.AddressU != gvk::TEXTURE_ADDRESS_BORDER) && (desc.AddressV != gvk::TEXTURE_ADDRESS_BORDER) &&
        (desc.AddressW != gvk::TEXTURE_ADDRESS_BORDER))
    {
        for (int i = 0; i < 4; ++i)
        {
            desc.BorderColor[i] = 0.0f;
        }
    }

    if ((desc.Filter != gvk::FILTER_ANISOTROPIC) && (desc.Filter != gvk::FILTER_COMPARISON_ANISOTROPIC))
    {
        desc.MaxAnisotropy = 1;
    }
}
} // namespace dx11StateUtils
} // namespace xray::render::RENDER_NAMESPACE
