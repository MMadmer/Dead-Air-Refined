#include "stdafx.h"
#include "StateUtils.h"

namespace xray::render
{
namespace StateUtils
{
gvk::FillMode ConvertFillMode(gvk::LegacyFillMode Mode)
{
    switch (Mode)
    {
    case gvk::LEGACY_FILL_WIREFRAME: return gvk::FILL_WIREFRAME;
    case gvk::LEGACY_FILL_SOLID: return gvk::FILL_SOLID;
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

namespace
{
template <class State, class Desc>
State* Made(HRESULT (gvk::Device::*create)(const Desc*, State**), const Desc& desc)
{
    State* state = nullptr;
    R_CHK((HW.pDevice->*create)(&desc, &state));
    state->Release();
    return state;
}
} // namespace

gvk::RasterizerState* MakeState(gvk::RasterizerDesc desc)
{
    return Made(&gvk::Device::CreateRasterizerState, desc);
}

gvk::DepthStencilState* MakeState(gvk::DepthStencilDesc desc)
{
    ValidateState(desc);
    return Made(&gvk::Device::CreateDepthStencilState, desc);
}

gvk::BlendState* MakeState(gvk::BlendDesc desc)
{
    ValidateState(desc);
    return Made(&gvk::Device::CreateBlendState, desc);
}
} // namespace StateUtils
} // namespace xray::render
