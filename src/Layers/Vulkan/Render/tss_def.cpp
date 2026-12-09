#include "stdafx.h"
#pragma hdrstop

#include "tss_def.h"

#include "Layers/Vulkan/Backend/dx11StateUtils.h"

namespace xray::render::RENDER_NAMESPACE
{
// TODO: DX11: Implement equivalent for SimulatorStates::record for DX11
void SimulatorStates::record(dx11State*& state)
{
    // VERIFY(!"SimulatorStates::record not implemented!");
    state = dx11State::Create(*this);
}

void SimulatorStates::set_RS(u32 a, u32 b)
{
    // Search duplicates
    for (int t = 0; t < int(States.size()); t++)
    {
        State& S = States[t];
        if ((0 == S.type) && (a == S.v1))
        {
            States.erase(States.begin() + t);
            break;
        }
    }

    // Register
    State st;
    st.set_RS(a, b);
    States.push_back(st);
}

void SimulatorStates::set_TSS(u32 a, u32 b, u32 c)
{
    // Search duplicates
    for (int t = 0; t < int(States.size()); t++)
    {
        State& S = States[t];
        if ((1 == S.type) && (a == S.v1) && (b == S.v2))
        {
            States.erase(States.begin() + t);
            break;
        }
    }

    // Register
    State st;
    st.set_TSS(a, b, c);
    States.push_back(st);
}

void SimulatorStates::set_SAMP(u32 a, u32 b, u32 c)
{
    // Search duplicates
    for (int t = 0; t < int(States.size()); t++)
    {
        State& S = States[t];
        if ((2 == S.type) && (a == S.v1) && (b == S.v2))
        {
            States.erase(States.begin() + t);
            break;
        }
    }

    // Register
    State st;
    st.set_SAMP(a, b, c);
    States.push_back(st);
}

BOOL SimulatorStates::equal(SimulatorStates& S)
{
    if (States.size() != S.States.size())
        return FALSE;
    if (0 != memcmp(&*States.begin(), &*S.States.begin(), States.size() * sizeof(State)))
        return FALSE;
    return TRUE;
}

void SimulatorStates::clear() { States.clear(); }

void SimulatorStates::UpdateState(dx11State& state) const
{
    for (u32 it = 0; it < States.size(); it++)
    {
        const State& S = States[it];
        if (S.type == 0)
        {
            switch (S.v1)
            {
            case gvk::RS_STENCILREF: state.UpdateStencilRef(S.v2); break;
            case gvk::RS_ALPHAREF: state.UpdateAlphaRef(S.v2); break;
            }
        }
    }
}

void SimulatorStates::UpdateDesc(gvk::RasterizerDesc& desc) const
{
    for (u32 it = 0; it < States.size(); it++)
    {
        const State& S = States[it];
        if (S.type == 0)
        {
            // CHK_DX(HW.pDevice->SetRenderState        ((gvk::RenderStateType)S.v1,S.v2));
            switch (S.v1)
            {
            case gvk::RS_FILLMODE:
                if (S.v2 == gvk::LEGACY_FILL_SOLID)
                    desc.FillMode = gvk::FILL_SOLID;
                else
                {
                    VERIFY(S.v2 == gvk::LEGACY_FILL_WIREFRAME);
                    desc.FillMode = gvk::FILL_WIREFRAME;
                }
                break;

            case gvk::RS_CULLMODE:
                desc.CullMode = dx11StateUtils::ConvertCullMode((gvk::LegacyCull)S.v2);
                break;
            /*
            switch (S.v2)
            {
            case gvk::LEGACY_CULL_NONE:
                desc.CullMode = D3Dxx_CULL_NONE;
                break;
            case gvk::LEGACY_CULL_CW:
                desc.CullMode = D3Dxx_CULL_FRONT;
                break;
            case gvk::LEGACY_CULL_CCW:
                desc.CullMode = D3Dxx_CULL_BACK;
                break;
            default:
                VERIFY(!"Unexpected cull mode!");
            }
        break;
        */

            //  desc.FrontCounterClockwise = FALSE;

            //  TODO: DX11: Check how to scale unit for depth bias
            case gvk::RS_DEPTHBIAS:
                VERIFY(0);
                break;

            //  desc.DepthBiasClamp = 0.0f;

            //  TODO: DX11: Check slope scaled depth bias is used
            case gvk::RS_SLOPESCALEDEPTHBIAS:
                // desc.SlopeScaledDepthBias = 0.0f;
                VERIFY(0);
                break;

            //  desc.DepthClipEnable = TRUE;

            case gvk::RS_SCISSORTESTENABLE:
                desc.ScissorEnable = S.v2;
                break;

                // desc.MultisampleEnable = FALSE;
                // desc.AntialiasedLineEnable = FALSE;
            }
        }

        // case 1:
        //
        // CHK_DX(HW.pDevice->SetTextureStageState  (S.v1,(gvk::TextureStageStateType)S.v2,S.v3));
        //  TODO: DX11: Enable
        //  VERIFY(!"DirectX 10 doesn't support texture stage states. Implement shader instead!");
        //  break;
    }
}

void SimulatorStates::UpdateDesc(gvk::DepthStencilDesc& desc) const
{
    for (u32 it = 0; it < States.size(); it++)
    {
        const State& S = States[it];
        if (S.type == 0)
        {
            switch (S.v1)
            {
            case gvk::RS_ZENABLE: desc.DepthEnable = S.v2 ? 1 : 0; break;

            case gvk::RS_ZWRITEENABLE:
                desc.DepthWriteMask = S.v2 ? gvk::DEPTH_WRITE_MASK_ALL : gvk::DEPTH_WRITE_MASK_ZERO;
                break;

            case gvk::RS_ZFUNC: desc.DepthFunc = dx11StateUtils::ConvertCmpFunction((gvk::CmpFunc)S.v2); break;

            case gvk::RS_STENCILENABLE: desc.StencilEnable = S.v2 ? 1 : 0; break;

            case gvk::RS_STENCILMASK: desc.StencilReadMask = (u8)S.v2; break;

            case gvk::RS_STENCILWRITEMASK: desc.StencilWriteMask = (u8)S.v2; break;

            case gvk::RS_STENCILFAIL:
                desc.FrontFace.StencilFailOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_STENCILZFAIL:
                desc.FrontFace.StencilDepthFailOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_STENCILPASS:
                desc.FrontFace.StencilPassOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_STENCILFUNC:
                desc.FrontFace.StencilFunc = dx11StateUtils::ConvertCmpFunction((gvk::CmpFunc)S.v2);
                break;

            case gvk::RS_CCW_STENCILFAIL:
                desc.BackFace.StencilFailOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_CCW_STENCILZFAIL:
                desc.BackFace.StencilDepthFailOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_CCW_STENCILPASS:
                desc.BackFace.StencilPassOp = dx11StateUtils::ConvertStencilOp((gvk::LegacyStencilOp)S.v2);
                break;

            case gvk::RS_CCW_STENCILFUNC:
                desc.BackFace.StencilFunc = dx11StateUtils::ConvertCmpFunction((gvk::CmpFunc)S.v2);
                break;
            }
        }
    }
}

void SimulatorStates::UpdateDesc(gvk::BlendDesc& desc) const
{
    for (u32 it = 0; it < States.size(); it++)
    {
        const State& S = States[it];
        if (S.type == 0)
        {
            switch (S.v1)
            {
            case XRDX11RS_ALPHATOCOVERAGE:
                for (int i = 0; i < 8; ++i)
                    desc.AlphaToCoverageEnable = S.v2 ? 1 : 0;
                break;

            case XRDX11RS_INDEPENDENTBLEND:
                desc.IndependentBlendEnable = S.v2 ? 1 : 0;
                break;

            case XRDX11RS_ALPHABLENDENABLE1:
                desc.RenderTarget[1].BlendEnable = S.v2 ? 1 : 0;
                break;

            case XRDX11RS_SRCBLEND1:
                desc.RenderTarget[1].SrcBlend = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case XRDX11RS_DESTBLEND1:
                desc.RenderTarget[1].DestBlend = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case XRDX11RS_SRCBLENDALPHA1:
                desc.RenderTarget[1].SrcBlendAlpha = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case XRDX11RS_DESTBLENDALPHA1:
                desc.RenderTarget[1].DestBlendAlpha = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case gvk::RS_SRCBLEND:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].SrcBlend = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case gvk::RS_DESTBLEND:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].DestBlend = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            // gvk::RS_ALPHAFUNC

            case gvk::RS_BLENDOP:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].BlendOp = dx11StateUtils::ConvertBlendOp((gvk::LegacyBlendOp)S.v2);
                break;

            case gvk::RS_SRCBLENDALPHA:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].SrcBlendAlpha = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case gvk::RS_DESTBLENDALPHA:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].DestBlendAlpha = dx11StateUtils::ConvertBlendArg((gvk::LegacyBlend)S.v2);
                break;

            case gvk::RS_BLENDOPALPHA:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].BlendOpAlpha = dx11StateUtils::ConvertBlendOp((gvk::LegacyBlendOp)S.v2);
                break;

            case gvk::RS_ALPHABLENDENABLE:
                for (int i = 0; i < 8; ++i)
                    desc.RenderTarget[i].BlendEnable = S.v2 ? 1 : 0;
                break;

            case gvk::RS_COLORWRITEENABLE: desc.RenderTarget[0].RenderTargetWriteMask = (u8)S.v2; break;

            case gvk::RS_COLORWRITEENABLE1: desc.RenderTarget[1].RenderTargetWriteMask = (u8)S.v2; break;

            case gvk::RS_COLORWRITEENABLE2: desc.RenderTarget[2].RenderTargetWriteMask = (u8)S.v2; break;

            case gvk::RS_COLORWRITEENABLE3: desc.RenderTarget[3].RenderTargetWriteMask = (u8)S.v2; break;
            }
        }
    }
}

void SimulatorStates::UpdateDesc(gvk::SamplerDesc descArray[gvk::COMMONSHADER_SAMPLER_SLOT_COUNT],
    bool SamplerUsed[gvk::COMMONSHADER_SAMPLER_SLOT_COUNT], int iBaseSamplerIndex) const
{
    const int MipfilterLinear = 0x01;
    const int MagfilterLinear = 0x04;
    const int MinfilterLinear = 0x10;
    const int AllfilterLinear = 0x15;
    const int FilterAnisotropic = 0x40;
    const int FilterComparison = 0x80;

    for (u32 it = 0; it < States.size(); it++)
    {
        const State& S = States[it];
        if (S.type == 2)
        {
            int iSamplerIndex = int(S.v1);
            iSamplerIndex -= iBaseSamplerIndex;

            if ((iSamplerIndex >= gvk::COMMONSHADER_SAMPLER_SLOT_COUNT) || iSamplerIndex < 0)
                continue;

            SamplerUsed[iSamplerIndex] = true;
            gvk::SamplerDesc& desc = descArray[iSamplerIndex];

            switch (S.v2)
            {
            // gvk::Filter Filter;
            case gvk::SAMP_MAGFILTER: /* D3DTEXTUREFILTER filter to use for magnification */
                switch (S.v3)
                {
                case gvk::TEXF_NONE:
                case gvk::TEXF_POINT: desc.Filter = (gvk::Filter)(desc.Filter & (~MagfilterLinear)); break;
                case gvk::TEXF_LINEAR:
                    desc.Filter = (gvk::Filter)(desc.Filter | MagfilterLinear);
                    //desc.Filter |= MagfilterLinear;
                    break;
                default: NODEFAULT;
                }
                break;

            case gvk::SAMP_MINFILTER: /* D3DTEXTUREFILTER filter to use for minification */
                switch (S.v3)
                {
                case gvk::TEXF_NONE:
                case gvk::TEXF_POINT:
                    // desc.Filter &= ~MinfilterLinear;
                    desc.Filter = (gvk::Filter)(desc.Filter & (~MinfilterLinear));
                    break;
                case gvk::TEXF_LINEAR:
                    desc.Filter = (gvk::Filter)(desc.Filter | MinfilterLinear);
                    // desc.Filter |= MinfilterLinear;
                    break;
                default: NODEFAULT;
                }
                break;

            case gvk::SAMP_MIPFILTER: /* D3DTEXTUREFILTER filter to use between mipmaps during minification */
                switch (S.v3)
                {
                case gvk::TEXF_NONE:
                case gvk::TEXF_POINT:
                    desc.Filter = (gvk::Filter)(desc.Filter & (~MipfilterLinear));
                    // desc.Filter &= ~MipfilterLinear;
                    break;
                case gvk::TEXF_LINEAR:
                    desc.Filter = (gvk::Filter)(desc.Filter | MipfilterLinear);
                    // desc.Filter |= MipfilterLinear;
                    break;
                default: NODEFAULT;
                }
                break;

            case XRDX11SAMP_ANISOTROPICFILTER:
                if (S.v3)
                    desc.Filter = (gvk::Filter)(desc.Filter | FilterAnisotropic);
                // desc.Filter |= FilterAnisotropic;
                else
                    desc.Filter = (gvk::Filter)(desc.Filter & (~FilterAnisotropic));
                // desc.Filter &= ~FilterAnisotropic;
                break;

            case XRDX11SAMP_COMPARISONFILTER:
                if (S.v3)
                    desc.Filter = (gvk::Filter)(desc.Filter | FilterComparison);
                // desc.Filter |= FilterComparison;
                else
                    desc.Filter = (gvk::Filter)(desc.Filter & (~FilterComparison));
                // desc.Filter &= ~FilterComparison;
                break;

            // D3Dxx_TEXTURE_ADDRESS_MODE AddressU;
            case gvk::SAMP_ADDRESSU: /* gvk::TextureAddress for U coordinate */
                desc.AddressU = dx11StateUtils::ConvertTextureAddressMode(gvk::TextureAddress(S.v3));
                break;

            case gvk::SAMP_ADDRESSV: /* gvk::TextureAddress for V coordinate */
                desc.AddressV = dx11StateUtils::ConvertTextureAddressMode(gvk::TextureAddress(S.v3));
                break;

            case gvk::SAMP_ADDRESSW: /* gvk::TextureAddress for W coordinate */
                desc.AddressW = dx11StateUtils::ConvertTextureAddressMode(gvk::TextureAddress(S.v3));
                break;

            // FLOAT MipLODBias
            case gvk::SAMP_MIPMAPLODBIAS:
                desc.MipLODBias = *((float*)(&(S.v3)));
                break;

            // UINT MaxAnisotropy;
            case gvk::SAMP_MAXANISOTROPY:
                desc.MaxAnisotropy = S.v3;
                break;

            // D3Dxx_COMPARISON_FUNC ComparisonFunc;
            case XRDX11SAMP_COMPARISONFUNC:
                desc.ComparisonFunc = (gvk::ComparisonFunc)S.v3;
                break;

            // FLOAT BorderColor[4];
            case gvk::SAMP_BORDERCOLOR:
            {
                desc.BorderColor[0] = ((S.v3 >> 16) & 0xff) / 255.0f;
                desc.BorderColor[1] = ((S.v3 >> 8) & 0xff) / 255.0f;
                desc.BorderColor[2] = ((S.v3) & 0xff) / 255.0f;
                desc.BorderColor[3] = ((S.v3 >> 24) & 0xff) / 255.0f;
            }
            break;

            // FLOAT MinLOD;
            case XRDX11SAMP_MINLOD:
                desc.MinLOD = (FLOAT)S.v3;
                break;

            // FLOAT MaxLOD;
            case gvk::SAMP_MAXMIPLEVEL: desc.MaxLOD = (FLOAT)S.v3; break;
            }
        }
    }

    // Validate data
    for (int i = 0; i < gvk::COMMONSHADER_SAMPLER_SLOT_COUNT; ++i)
    {
        gvk::SamplerDesc& desc = descArray[i];
        if (desc.Filter & FilterAnisotropic)
        {
            desc.Filter = (gvk::Filter)(desc.Filter | AllfilterLinear);
            // desc.Filter |= AllfilterLinear;
        }

        VERIFY(desc.MinLOD <= desc.MaxLOD);
        if (desc.MinLOD > desc.MaxLOD)
            desc.MaxLOD = desc.MinLOD;
    }
}

} // namespace xray::render::RENDER_NAMESPACE
