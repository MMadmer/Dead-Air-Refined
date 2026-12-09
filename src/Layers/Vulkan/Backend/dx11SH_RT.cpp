#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "dx11TextureUtils.h"

namespace xray::render::RENDER_NAMESPACE
{
CRT::~CRT()
{
    destroy();

    // release external reference
    RImplementation.Resources->_DeleteRT(this);
}

void CRT::create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= {}*/)
{
    if (pSurface)
        return;

    R_ASSERT(HW.pDevice && Name && Name[0] && w && h);
    _order = CPU::QPC(); // Device.GetTimerGlobal()->GetElapsed_clk();

    dwWidth = w;
    dwHeight = h;
    fmt = f;
    sampleCount = SampleCount;
    n_slices = slices_num;

    //	DirectX 10 supports non-power of two textures
    // Pow2
    // if (!btwIsPow2(w) || !btwIsPow2(h))
    //{
    //	if (!HW.Caps.raster.bNonPow2)	return;
    //}

    // Check width-and-height of render target surface
    if (w > gvk::REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return;
    if (h > gvk::REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return;

    // Select usage
    u32 usage = gvk::LEGACY_USAGE_RENDERTARGET;
    gvk::Format dx11FMT;

    switch (fmt)
    {
    case FMT_D32S8X24:
        dx11FMT = gvk::FORMAT_R32G8X24_TYPELESS;
        usage = gvk::LEGACY_USAGE_DEPTHSTENCIL;
        break;

    case gvk::FMT_D24S8:
    case gvk::FMT_D24X8:
    case gvk::FMT_D24X4S4:
        dx11FMT = gvk::FORMAT_R24G8_TYPELESS;
        usage = gvk::LEGACY_USAGE_DEPTHSTENCIL;
        break;

    case gvk::FMT_D32F_LOCKABLE:
        dx11FMT = gvk::FORMAT_R32_TYPELESS;
        usage = gvk::LEGACY_USAGE_DEPTHSTENCIL;
        break;

    case gvk::FMT_D16:
    case gvk::FMT_D16_LOCKABLE:
        dx11FMT = gvk::FORMAT_R16_TYPELESS;
        usage = gvk::LEGACY_USAGE_DEPTHSTENCIL;
        break;

    default:
        dx11FMT = dx11TextureUtils::ConvertTextureFormat(fmt);
        break;
    }

    const bool useAsDepth = usage == gvk::LEGACY_USAGE_DEPTHSTENCIL;

    // Validate render-target usage
    u32 required = gvk::FORMAT_SUPPORT_TEXTURE2D;

    if (useAsDepth)
        required |= gvk::FORMAT_SUPPORT_DEPTH_STENCIL;
    else
        required |= gvk::FORMAT_SUPPORT_RENDER_TARGET;

    if (!HW.CheckFormatSupport(dx11FMT, required))
        return;

    if (flags.test(CreateBase))
    {
        dwFlags |= CreateBase;
        if (!useAsDepth)
        {
            u32 idx;
            char const* str = strrchr(Name, '_');
            sscanf(++str, "%u", &idx);
            R_CHK(HW.m_pSwapChain->GetBuffer(idx, __uuidof(gvk::Texture2D), (LPVOID*)&pSurface));
        }
    }

    // Try to create texture/surface
    RImplementation.Resources->Evict();

    // Create the render target texture
    gvk::Texture2DDesc desc{};
    if (pSurface)
        pSurface->GetDesc(&desc);
    else
    {
        desc.Width = dwWidth;
        desc.Height = dwHeight;
        desc.MipLevels = 1;
        // A chain of levels: the count rides the flags (a reset makes it again with the same).
        if (flags.test(CreateMips) && !useAsDepth && SampleCount <= 1)
        {
            desc.MipLevels = std::max((flags.get() >> MipsShift) & 31u, 1u);
            dwFlags |= CreateMips | (desc.MipLevels << MipsShift);
        }
        desc.ArraySize = n_slices;
        desc.Format = dx11FMT;
        desc.SampleDesc.Count = SampleCount;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE | (useAsDepth ? gvk::BIND_DEPTH_STENCIL : gvk::BIND_RENDER_TARGET);

        if (SampleCount > 1)
        {
            // For feature level 10.0 and lower we can't have both SRV and DSV for a texture
            if (HW.FeatureLevel <= gvk::FEATURE_LEVEL_10_0 && useAsDepth)
                desc.BindFlags &= ~gvk::BIND_SHADER_RESOURCE; // remove SRV flag

            if (RImplementation.o.msaa_opt)
            {
                desc.SampleDesc.Quality = u32(gvk::STANDARD_MULTISAMPLE_PATTERN);
            }
        }

        if (flags.test(CreateUAV))
        {
            dwFlags |= CreateUAV;

            if (HW.FeatureLevel >= gvk::FEATURE_LEVEL_11_0 && !useAsDepth && SampleCount == 1 &&
                HW.CheckFormatSupport(dx11FMT, gvk::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW))
            {
                desc.BindFlags |= gvk::BIND_UNORDERED_ACCESS;
            }
        }

        CHK_DX(HW.pDevice->CreateTexture2D(&desc, NULL, &pSurface));
    }

#ifdef DEBUG
    if (pSurface)
    {
        HW.stats_manager.increment_stats_rtarget(pSurface);
        pSurface->SetPrivateData(WKPDID_D3DDebugObjectName, cName.size(), cName.c_str());
        Msg("* created RT(%s), %dx%d, format = %d samples = %d", Name, w, h, desc.Format, SampleCount);
    }
#endif

    // OK
    if (useAsDepth)
    {
        gvk::DepthStencilViewDesc ViewDesc{};

        if (SampleCount <= 1)
        {
            ViewDesc.ViewDimension = n_slices > 1 ? gvk::DSV_DIMENSION_TEXTURE2DARRAY : gvk::DSV_DIMENSION_TEXTURE2D;
            if (n_slices > 1)
                ViewDesc.Texture2DArray.ArraySize = n_slices;
        }
        else
        {
            ViewDesc.ViewDimension = n_slices > 1 ? gvk::DSV_DIMENSION_TEXTURE2DMSARRAY : gvk::DSV_DIMENSION_TEXTURE2DMS;
            if (n_slices > 1)
                ViewDesc.Texture2DMSArray.ArraySize = n_slices;
        }

        switch (desc.Format)
        {
        case gvk::FORMAT_R16_TYPELESS:
            ViewDesc.Format = gvk::FORMAT_D16_UNORM;
            break;

        case gvk::FORMAT_R24G8_TYPELESS:
            ViewDesc.Format = gvk::FORMAT_D24_UNORM_S8_UINT;
            break;

        case gvk::FORMAT_R32_TYPELESS:
            ViewDesc.Format = gvk::FORMAT_D32_FLOAT;
            break;

        case gvk::FORMAT_R32G8X24_TYPELESS:
            ViewDesc.Format = gvk::FORMAT_D32_FLOAT_S8X24_UINT;
            break;

        default:
            ViewDesc.Format = desc.Format;
        }

        CHK_DX(HW.pDevice->CreateDepthStencilView(pSurface, &ViewDesc, &dsv_all));
#if defined(DEBUG)
        {
            char name[128];
            xr_sprintf(name, "%s:all", Name);
            dsv_all->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(name), name);
        }
#endif

        dsv_per_slice.resize(n_slices);
        for (int idx = 0; idx < n_slices; ++idx)
        {
            if (SampleCount <= 1)
            {
                ViewDesc.Texture2DArray.ArraySize = 1;
                ViewDesc.Texture2DArray.FirstArraySlice = idx;
            }
            else
            {
                ViewDesc.Texture2DMSArray.ArraySize = 1;
                ViewDesc.Texture2DMSArray.FirstArraySlice = idx;
            }
            CHK_DX(HW.pDevice->CreateDepthStencilView(pSurface, &ViewDesc, &dsv_per_slice[idx]));
#ifdef DEBUG
            {
                char name[128];
                xr_sprintf(name, "%s:s%d", Name, idx);
                dsv_per_slice[idx]->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(name), name);
            }
#endif
        }
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
        {
            set_slice_write(id, -1);
        }
    }
    else
        CHK_DX(HW.pDevice->CreateRenderTargetView(pSurface, 0, &pRT));

    if (desc.BindFlags & gvk::BIND_UNORDERED_ACCESS)
    {
        gvk::UnorderedAccessViewDesc UAVDesc{};
        UAVDesc.Format = dx11FMT;
        UAVDesc.ViewDimension = n_slices > 1 ? gvk::UAV_DIMENSION_TEXTURE2DARRAY : gvk::UAV_DIMENSION_TEXTURE2D;
        if (n_slices > 1)
            UAVDesc.Texture2DArray.ArraySize = n_slices;
        CHK_DX(HW.pDevice->CreateUnorderedAccessView(pSurface, &UAVDesc, &pUAView));
    }
    if (!(desc.BindFlags & gvk::BIND_SHADER_RESOURCE))
    {
        // pTexture->surface_set(pSurface) creates shader resource view
        // which requires gvk::BIND_SHADER_RESOURCE flag to be set.
        // Usually, it isn't set swapchain's buffers.
        return;
    }

    pTexture = RImplementation.Resources->_CreateTexture(Name);
    pTexture->surface_set(pSurface);
}

void CRT::destroy()
{
    if (pTexture._get())
    {
        pTexture->surface_set(0);
        pTexture = NULL;
    }
    _RELEASE(pRT);
    for (auto& dsv : dsv_per_slice)
    {
        _RELEASE(dsv);
    }
    _RELEASE(dsv_all);

    HW.stats_manager.decrement_stats_rtarget(pSurface);
    _RELEASE(pSurface);
    _RELEASE(pUAView);
}

void CRT::set_slice_read(int slice)
{
    VERIFY(slice <= n_slices || slice == -1);
    pTexture->set_slice(slice);
}

void CRT::set_slice_write(u32 context_id, int slice)
{
    VERIFY(slice <= n_slices || slice == -1);
    pZRT[context_id] = (slice < 0) ? dsv_all : dsv_per_slice[slice];
}


void CRT::reset_begin() { destroy(); }
void CRT::reset_end() { create(cName.c_str(), dwWidth, dwHeight, fmt, sampleCount, n_slices, { dwFlags }); }

void CRT::resolve_into(CRT& destination) const // TODO: this should be moved into backend
{
    VERIFY(fmt == destination.fmt); // only RTs with same format supported
    auto srcSurf = pTexture->surface_get();
    auto destSurf = destination.pTexture->surface_get();
    HW.get_context(CHW::IMM_CTX_ID)->ResolveSubresource(destSurf, 0,
        srcSurf, 0, dx11TextureUtils::ConvertTextureFormat(fmt));
    _RELEASE(srcSurf);
    _RELEASE(destSurf);
}

void resptrcode_crt::create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= 0*/)
{
    _set(RImplementation.Resources->_CreateRT(Name, w, h, f, SampleCount, slices_num, flags));
}

//////////////////////////////////////////////////////////////////////////
/*	DX10 cut
CRTC::CRTC			()
{
    if (pSurface)	return;

    pSurface									= NULL;
    pRT[0]=pRT[1]=pRT[2]=pRT[3]=pRT[4]=pRT[5]	= NULL;
    dwSize										= 0;
    fmt											= gvk::FMT_UNKNOWN;
}
CRTC::~CRTC			()
{
    destroy			();

    // release external reference
    DEV->_DeleteRTC	(this);
}

void CRTC::create	(LPCSTR Name, u32 size,	gvk::LegacyFormat f)
{
    R_ASSERT	(HW.pDevice && Name && Name[0] && size && btwIsPow2(size));
    _order		= CPU::QPC();	//Device.GetTimerGlobal()->GetElapsed_clk();

    HRESULT		_hr;

    dwSize		= size;
    fmt			= f;

    // Get caps
    //gvk::Caps9	caps;
    //R_CHK		(HW.pDevice->GetDeviceCaps(&caps));

    //	DirectX 10 supports non-power of two textures
    // Pow2
    //if (!btwIsPow2(size))
    //{
    //	if (!HW.Caps.raster.bNonPow2)	return;
    //}

    // Check width-and-height of render target surface
    if (size>D3Dxx_REQ_TEXTURECUBE_DIMENSION)		return;

    //	TODO: DX11: Validate cube texture format
    // Validate render-target usage
    //_hr = HW.pD3D->CheckDeviceFormat(
    //	HW.DevAdapter,
    //	HW.m_DriverType,
    //	HW.Caps.fTarget,
    //	gvk::LEGACY_USAGE_RENDERTARGET,
    //	gvk::RTYPE_CUBETEXTURE,
    //	f
    //	);
    //if (FAILED(_hr))					return;

    // Try to create texture/surface
    DEV->Evict					();
    _hr = HW.pDevice->CreateCubeTexture	(size, 1, gvk::LEGACY_USAGE_RENDERTARGET, f, gvk::POOL_DEFAULT, &pSurface,NULL);
    if (FAILED(_hr) || (0==pSurface))	return;

    // OK
    Msg			("* created RTc(%s), 6(%d)",Name,size);
    for (u32 face=0; face<6; face++)
        R_CHK	(pSurface->GetCubeMapSurface	((gvk::CubemapFaces)face, 0, pRT+face));
    pTexture	= DEV->_CreateTexture	(Name);
    pTexture->surface_set						(pSurface);
}

void CRTC::destroy		()
{
    pTexture->surface_set	(0);
    pTexture				= NULL;
    for (u32 face=0; face<6; face++)
        _RELEASE	(pRT[face]	);
    _RELEASE	(pSurface	);
}
void CRTC::reset_begin	()
{
    destroy		();
}
void CRTC::reset_end	()
{
    create		(*cName,dwSize,fmt);
}

void resptrcode_crtc::create(LPCSTR Name, u32 size, gvk::LegacyFormat f)
{
    _set		(DEV->_CreateRTC(Name,size,f));
}
*/
} // namespace xray::render::RENDER_NAMESPACE
