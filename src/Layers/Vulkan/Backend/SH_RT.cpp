#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Core/vk_api.h"
#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "TextureUtils.h"

namespace xray::render
{
CRT::~CRT()
{
    destroy();

    // release external reference
    RImplementation.Resources->_DeleteRT(this);
}

void CRT::create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= {}*/,
    const TargetPlace& place /*= {}*/)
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
        dx11FMT = TextureUtils::ConvertTextureFormat(fmt);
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
            R_CHK(HW.m_pSwapChain->GetBuffer(idx, &pSurface));
        }
    }

    // Try to create texture/surface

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
            desc.SampleDesc.Quality = u32(gvk::STANDARD_MULTISAMPLE_PATTERN);
        }

        if (flags.test(CreateUAV))
        {
            dwFlags |= CreateUAV;

            if (!useAsDepth && SampleCount == 1 &&
                HW.CheckFormatSupport(dx11FMT, gvk::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW))
            {
                desc.BindFlags |= gvk::BIND_UNORDERED_ACCESS;
            }
        }

        if (place.heap)
            CHK_DX(gvk::CreateTransientTexture(place.heap, place.offset, desc, &pSurface));
        else
            CHK_DX(HW.pDevice->CreateTexture2D(&desc, nullptr, &pSurface));
    }

    if (pSurface)
        pSurface->SetDebugName(cName.c_str());
#ifdef DEBUG
    if (pSurface)
    {
        HW.stats_manager.increment_stats_rtarget(pSurface);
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
            dsv_all->SetDebugName(name);
        }
#endif

        dsv_per_slice.resize(n_slices);
        for (u32 idx = 0; idx < n_slices; ++idx)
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
                xr_sprintf(name, "%s:s%u", Name, idx);
                dsv_per_slice[idx]->SetDebugName(name);
            }
#endif
        }
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
        {
            set_slice_write(id, -1);
        }
    }
    else
        CHK_DX(HW.pDevice->CreateRenderTargetView(pSurface, nullptr, &pRT));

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
        pTexture->surface_set(nullptr);
        pTexture = nullptr;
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


void CRT::swap_surface(CBackend& cmd_list, CRT& other)
{
    R_ASSERT(dwWidth == other.dwWidth && dwHeight == other.dwHeight && fmt == other.fmt && dwFlags == other.dwFlags &&
        n_slices == 1 && other.n_slices == 1);
    std::swap(pSurface, other.pSurface);
    std::swap(pRT, other.pRT);
    std::swap(pUAView, other.pUAView);
    for (CRT* target : {this, &other})
    {
        for (u32 slot = 0; slot < 4; ++slot)
        {
            if (cmd_list.get_RT(slot) == target->pRT)
                cmd_list.set_RT(nullptr, slot);
        }
        target->pTexture->surface_set(target->pSurface);
    }
}

void CRT::reset_begin() { destroy(); }
void CRT::reset_end() { create(cName.c_str(), dwWidth, dwHeight, fmt, sampleCount, n_slices, { dwFlags }); }

void resptrcode_crt::create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount /*= 1*/, u32 slices_num /*=1*/, Flags32 flags /*= 0*/)
{
    _set(RImplementation.Resources->_CreateRT(Name, w, h, f, SampleCount, slices_num, flags));
}

void resptrcode_crt::create(const FrameMemory& memory, FrameTarget target)
{
    FrameShape shape;
    TargetPlace place;
    if (memory.place(target, shape, place))
    {
        _set(RImplementation.Resources->_CreateRT(frame_target_name(target), shape.width, shape.height, shape.format, 1, 1,
            Flags32{shape.storage ? u32(CRT::CreateUAV) : 0u}, place));
    }
    else
        destroy();
}

} // namespace xray::render
