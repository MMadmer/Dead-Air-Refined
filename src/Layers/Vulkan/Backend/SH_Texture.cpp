#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"

#include "xrEngine/tntQAVI.h"
#include "xrEngine/xrTheora_Surface.h"
#include "xrEngine/da_media.h"

#include "StateManager/ShaderResourceStateCache.h"
#include "Layers/Vulkan/Deferred/da_texload.h"
#include "Layers/Vulkan/Render/da_texture_stream.h"
#include "Layers/Vulkan/Core/vk_api.h"
#include "xrCore/Hitches.h"

#define PRIORITY_HIGH 12
#define PRIORITY_NORMAL 8
#define PRIORITY_LOW 4

namespace xray::render
{
namespace
{
std::atomic<u32> textureSliceEpoch{ 1 };
std::atomic<u32> liveTextures{ 0 };
}

u32 da_texload_live_textures() { return liveTextures.load(std::memory_order_relaxed); }

void resptrcode_texture::create(LPCSTR _name) { _set(RImplementation.Resources->_CreateTexture(_name)); }
void resptrcode_texture::create_unloaded(LPCSTR _name) { _set(RImplementation.Resources->_CreateTexture(_name, false)); }
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CTexture::CTexture()
{
    liveTextures.fetch_add(1, std::memory_order_relaxed);
    pSurface = nullptr;
    m_pSRView = nullptr;
    pAVI = nullptr;
    pTheora = nullptr;
    desc_cache = nullptr;
    seqMSPF = 0;
    flags.MemoryUsage = 0;
    flags.bLoaded = false;
    flags.bUser = false;
    flags.seqCycles = FALSE;
    m_material = 1.0f;
    bind = MakeDelegate<&CTexture::apply_load>(this);
}

CTexture::~CTexture()
{
    Unload();

    // release external reference
    RImplementation.Resources->_DeleteTexture(this);
    liveTextures.fetch_sub(1, std::memory_order_relaxed);
}

void CTexture::release_alt_surface()
{
    _RELEASE(m_altAll);
    for (auto& srv : m_altSlices)
        _RELEASE(srv);
    m_altSlices.clear();
    _RELEASE(m_altSurface);
}

void CTexture::release_surface_views()
{
    bool aliasesOwnedView = m_pSRView && m_pSRView == srv_all;
    if (!aliasesOwnedView && m_pSRView)
    {
        aliasesOwnedView = std::find(srv_per_slice.begin(), srv_per_slice.end(), m_pSRView) != srv_per_slice.end() ||
            std::find(m_seqSRView.begin(), m_seqSRView.end(), m_pSRView) != m_seqSRView.end();
    }

    if (aliasesOwnedView)
        m_pSRView = nullptr;
    else
        _RELEASE(m_pSRView);

    _RELEASE(srv_all);
    for (auto& srv : srv_per_slice)
        _RELEASE(srv);
    srv_per_slice.clear();
}

void CTexture::surface_set(gvk::Resource* surf)
{

    // A surface set from outside is no streamed chain any more: the tail kept beside it goes, and so does a file
    // on its way (it would take the surface's place).
    if (m_stream.load(std::memory_order_relaxed) || m_tail || m_filePending.load(std::memory_order_relaxed))
    {
        da_texture_stream_forget(this);
        m_stream.store(0, std::memory_order_relaxed);
        m_filePending.store(false, std::memory_order_relaxed);
        m_noLevels = false;
        _RELEASE(m_tailView);
        _RELEASE(m_tail);
    }

    // The same surface again (the environment hands its sky and env cubes over every frame, seven views each):
    // its views stand, only the slice goes back to the whole.
    if (surf && surf == pSurface && (srv_all || m_pSRView))
    {
        if (srv_all)
            set_slice(-1);
        return;
    }

    // Back to the ping-pong partner: the two swap with their views.
    if (surf && surf == m_altSurface && m_altAll)
    {
        m_pSRView = nullptr;
        std::swap(pSurface, m_altSurface);
        std::swap(srv_all, m_altAll);
        srv_per_slice.swap(m_altSlices);
        desc_update();
        set_slice(-1);
        return;
    }

    // A 2D render target or UAV with its views waits as the partner; anything else goes.
    release_alt_surface();
    if (surf && pSurface && srv_all && desc_cache == pSurface && !(desc.MiscFlags & gvk::RESOURCE_MISC_TEXTURECUBE) &&
        (desc.BindFlags & (gvk::BIND_RENDER_TARGET | gvk::BIND_UNORDERED_ACCESS)))
    {
        m_pSRView = nullptr;
        m_altSurface = pSurface;
        m_altAll = srv_all;
        m_altSlices.swap(srv_per_slice);
        pSurface = nullptr;
        srv_all = nullptr;
    }

    if (surf)
        surf->AddRef();
    release_surface_views();
    _RELEASE(pSurface);

    pSurface = surf;

    if (pSurface)
    {
        desc_update();

        gvk::ResourceDimension type;
        pSurface->GetType(&type);
        if (gvk::RESOURCE_DIMENSION_TEXTURE2D == type)
        {
            gvk::ShaderResourceViewDesc ViewDesc{};

            if (desc.MiscFlags & gvk::RESOURCE_MISC_TEXTURECUBE)
            {
                ViewDesc.ViewDimension = gvk::SRV_DIMENSION_TEXTURECUBE;
                ViewDesc.TextureCube.MostDetailedMip = 0;
                ViewDesc.TextureCube.MipLevels = desc.MipLevels;
            }
            else
            {
                const bool isArray = desc.ArraySize > 1;
                if (desc.SampleDesc.Count <= 1)
                {
                    ViewDesc.ViewDimension = isArray ? gvk::SRV_DIMENSION_TEXTURE2DARRAY : gvk::SRV_DIMENSION_TEXTURE2D;
                    if (isArray)
                    {
                        ViewDesc.Texture2DArray.MipLevels = desc.MipLevels;
                        ViewDesc.Texture2DArray.ArraySize = desc.ArraySize;
                    }
                    else
                    {
                        ViewDesc.Texture2D.MipLevels = desc.MipLevels;
                    }
                }
                else
                {
                    ViewDesc.ViewDimension = isArray ? gvk::SRV_DIMENSION_TEXTURE2DMSARRAY : gvk::SRV_DIMENSION_TEXTURE2DMS;
                    if (isArray)
                    {
                        ViewDesc.Texture2DMSArray.ArraySize = desc.ArraySize;
                    }
                }
            }

            switch (desc.Format)
            {
            case gvk::FORMAT_R32G8X24_TYPELESS:
                ViewDesc.Format = gvk::FORMAT_R32_FLOAT_X8X24_TYPELESS;
                break;

            case gvk::FORMAT_R24G8_TYPELESS:
                ViewDesc.Format = gvk::FORMAT_R24_UNORM_X8_TYPELESS;
                break;

            case gvk::FORMAT_R32_TYPELESS:
                ViewDesc.Format = gvk::FORMAT_R32_FLOAT;
                break;

            case gvk::FORMAT_R16_TYPELESS:
                ViewDesc.Format = gvk::FORMAT_R16_FLOAT;
                break;
            }

            CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, &ViewDesc, &srv_all));

            srv_per_slice.resize(desc.ArraySize);
            for (u32 id = 0; id < desc.ArraySize; ++id)
            {
                if (desc.SampleDesc.Count <= 1)
                {
                    ViewDesc.Texture2DArray.ArraySize = 1;
                    ViewDesc.Texture2DArray.FirstArraySlice = id;
                }
                else
                {
                    ViewDesc.Texture2DMSArray.ArraySize = 1;
                    ViewDesc.Texture2DMSArray.FirstArraySlice = id;
                }
                CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, &ViewDesc, &srv_per_slice[id]));
            }
            set_slice(-1);
        }
        else
        {
            _RELEASE(m_pSRView);
            CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
        }
    }
}

gvk::Resource* CTexture::surface_get() const
{
    // Direct surface consumers need the same lazy residency guarantee as shader binding, and the whole chain.
    if (!flags.bLoaded && Device.b_is_Ready)
        const_cast<CTexture*>(this)->Load();
    if (m_stream.load(std::memory_order_relaxed))
        const_cast<CTexture*>(this)->Pin();

    if (pSurface)
        pSurface->AddRef();
    return pSurface;
}

void CTexture::PostLoad()
{
    if (pTheora)
        bind = MakeDelegate<&CTexture::apply_theora>(this);
    else if (pMedia)
        bind = MakeDelegate<&CTexture::apply_media>(this);
    else if (pAVI)
        bind = MakeDelegate<&CTexture::apply_avi>(this);
    else if (!seqDATA.empty())
        bind = MakeDelegate<&CTexture::apply_seq>(this);
    else
        bind = MakeDelegate<&CTexture::apply_normal>(this);
}

void CTexture::apply_load(CBackend& cmd_list, u32 dwStage)
{
    if (!flags.bLoaded)
        Load();
    else
        PostLoad();
    bind(cmd_list, dwStage);
};

void CTexture::Apply(CBackend& cmd_list, u32 dwStage) const
{
    m_bound_frame.store(Device.dwFrame, std::memory_order_relaxed);
    m_drawnMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
    if (m_stream.load(std::memory_order_relaxed))
    {
        // A pass with no gathered draw behind it this frame (a particle, a decal, a pass of its own) needs the whole.
        const u64 w = m_want.load(std::memory_order_relaxed);
        const u32 want = u32(w >> 32) == Device.dwFrame ? u32(w) : m_fullTop;
        const u32 resident = m_residentTop.load(std::memory_order_relaxed);
        if (want * 2 > resident)
            m_needMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
        // A level up is asked for while a mip above the bound one would serve the draw better.
        if (resident < m_fullTop && resident * 2 <= want)
            stream_ask(want);
    }

    if (dwStage < rstVertex) //	Pixel shader stage resources
    {
        cmd_list.SRVSManager.SetPSResource(dwStage, m_pSRView);
    }
    else if (dwStage < rstGeometry) //	Vertex shader stage resources
    {
        cmd_list.SRVSManager.SetVSResource(dwStage - rstVertex, m_pSRView);
    }
    else if (dwStage < rstHull) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetGSResource(dwStage - rstGeometry, m_pSRView);
    }
    else if (dwStage < rstDomain) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetHSResource(dwStage - rstHull, m_pSRView);
    }
    else if (dwStage < rstCompute) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetDSResource(dwStage - rstDomain, m_pSRView);
    }
    else if (dwStage < rstInvalid) //	Geometry shader stage resources
    {
        cmd_list.SRVSManager.SetCSResource(dwStage - rstCompute, m_pSRView);
    }
    else
        VERIFY("Invalid stage");
}

void CTexture::apply_theora(CBackend& cmd_list, u32 dwStage)
{
    // the media clock runs between frames too: a video on the loading screen plays while a level loads
    if (pTheora->Update(m_play_time != 0xFFFFFFFF ? m_play_time : da_media_time()))
    {
        gvk::ResourceDimension type;
        pSurface->GetType(&type);
        R_ASSERT(gvk::RESOURCE_DIMENSION_TEXTURE2D == type);
        gvk::Texture2D* T2D = (gvk::Texture2D*)pSurface;
        gvk::MappedSubresource mapData;
        RECT rect;
        rect.left = 0;
        rect.top = 0;
        rect.right = pTheora->Width(true);
        rect.bottom = pTheora->Height(true);
        R_CHK(HW.get_context(cmd_list.context_id)->Map(T2D, 0, gvk::MAP_WRITE_DISCARD, 0, &mapData));
        u32 _w = mapData.RowPitch / 4;
        int _pos = 0;
        pTheora->DecompressFrame((u32*)mapData.pData, _w - rect.right, _pos);
        VERIFY(u32(_pos) == rect.bottom * _w);

        HW.get_context(cmd_list.context_id)->Unmap(T2D, 0);
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_media(CBackend& cmd_list, u32 dwStage)
{
    if (pMedia->Update(da_media_time()))
    {
        gvk::Texture2D* T2D = (gvk::Texture2D*)pSurface;
        gvk::MappedSubresource mapData;
        if (SUCCEEDED(HW.get_context(cmd_list.context_id)->Map(T2D, 0, gvk::MAP_WRITE_DISCARD, 0, &mapData)))
        {
            const size_t row = size_t(pMedia->Width()) * 4;
            const u8* src = pMedia->Pixels();
            u8* dst = static_cast<u8*>(mapData.pData);
            for (u32 y = 0; y < pMedia->Height(); ++y, src += row, dst += mapData.RowPitch)
                memcpy(dst, src, row);
            HW.get_context(cmd_list.context_id)->Unmap(T2D, 0);
        }
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_avi(CBackend& cmd_list, u32 dwStage) const
{
    // AVI
    if (pAVI->NeedUpdate())
    {
        gvk::ResourceDimension type;
        pSurface->GetType(&type);
        R_ASSERT(gvk::RESOURCE_DIMENSION_TEXTURE2D == type);
        gvk::Texture2D* T2D = (gvk::Texture2D*)pSurface;
        gvk::MappedSubresource mapData;

        u8* ptr{};
        pAVI->GetFrame(&ptr);

        R_CHK(HW.get_context(CHW::IMM_CTX_ID)->Map(T2D, 0, gvk::MAP_WRITE_DISCARD, 0, &mapData));
        size_t rowSize = size_t(pAVI->m_dwWidth) * 4;
        if (mapData.RowPitch == rowSize)
            memcpy(mapData.pData, ptr, rowSize * pAVI->m_dwHeight);
        else
        {
            u8* destRow = static_cast<u8*>(mapData.pData);
            for (u32 row = 0; row < pAVI->m_dwHeight; ++row)
            {
                memcpy(destRow, ptr, rowSize);
                ptr += rowSize;
                destRow += mapData.RowPitch;
            }
        }
        HW.get_context(CHW::IMM_CTX_ID)->Unmap(T2D, 0);
    }
    Apply(cmd_list, dwStage);
}

void CTexture::apply_seq(CBackend& cmd_list, u32 dwStage)
{
    // SEQ
    u32 frame = Device.dwTimeContinual / seqMSPF; // Device.dwTimeGlobal
    const u32 frame_data = u32(seqDATA.size());
    if (flags.seqCycles)
    {
        u32 frame_id = frame % (frame_data * 2);
        if (frame_id >= frame_data)
            frame_id = (frame_data - 1) - (frame_id % frame_data);
        pSurface = seqDATA[frame_id];
        m_pSRView = m_seqSRView[frame_id];
    }
    else
    {
        u32 frame_id = frame % frame_data;
        pSurface = seqDATA[frame_id];
        m_pSRView = m_seqSRView[frame_id];
    }
    Apply(cmd_list, dwStage);
}

u64 CTexture::VideoBytes() const
{
    return gvk::ResourceBytes(pSurface) + (m_tail && m_tail != pSurface ? gvk::ResourceBytes(m_tail) : 0);
}

void CTexture::Pin()
{
    if (!flags.bLoaded)
        Load();
    if (m_stream.load(std::memory_order_relaxed))
        da_texture_stream_pin(this);
}

void CTexture::Ready()
{
    if (!flags.bLoaded)
        Load();
    if (m_stream.load(std::memory_order_relaxed))
        da_texture_stream_ready(this);
}

bool CTexture::Prepare(u32 top)
{
    if (!flags.bLoaded && m_filePending.load(std::memory_order_relaxed))
    {
        stream_ask(top);
        return false;
    }
    if (!flags.bLoaded)
        Load();
    if (!m_stream.load(std::memory_order_relaxed))
        return true;
    m_drawnMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
    m_needMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
    // The level above the bound one would pass `top`: a chain of odd sizes has no level of exactly that side.
    const u64 resident = m_residentTop.load(std::memory_order_relaxed);
    if (!m_filePending.load(std::memory_order_relaxed) && (resident >= m_fullTop || resident * 2 > top))
        return true;
    stream_ask(std::min(top, m_fullTop));
    return false;
}

bool CTexture::LoadAhead(Assets::Priority priority)
{
    if (flags.bLoaded)
        return true;
    if (!Device.b_is_Ready || m_filePending.load(std::memory_order_relaxed))
        return false;
    if (cName[0] == '$')
    {
        Load();
        return true;
    }
    da_texture_stream_file(this, priority);
    return false;
}

void CTexture::stream_ask(u32 top, Assets::Priority priority) const
{
    u32 asked = m_askedTop.load(std::memory_order_relaxed);
    do
    {
        if (top <= asked)
            return;
    } while (!m_askedTop.compare_exchange_weak(asked, top, std::memory_order_relaxed));
    da_texture_stream_ask(const_cast<CTexture*>(this), priority);
}

void CTexture::stream_floor(u32 top) const
{
    if (!m_stream.load(std::memory_order_relaxed))
        return;
    top = std::min(top, m_fullTop);
    u32 floor = m_floorTop.load(std::memory_order_relaxed);
    while (top > floor && !m_floorTop.compare_exchange_weak(floor, top, std::memory_order_relaxed))
    {
    }
    if (m_residentTop.load(std::memory_order_relaxed) < top)
        stream_ask(top);
}

void CTexture::stream_swap(gvk::Resource* surface, gvk::ShaderResourceView* view, u32 top,
    gvk::Resource*& old_surface, gvk::ShaderResourceView*& old_view)
{
    old_surface = pSurface;
    old_view = m_pSRView;
    pSurface = surface;
    m_pSRView = view;
    desc_cache = nullptr;
    m_streamSince = Device.dwTimeGlobal;
    m_needMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
    m_residentTop.store(top, std::memory_order_relaxed);
}

void CTexture::stream_to_tail(gvk::Resource*& old_surface, gvk::ShaderResourceView*& old_view)
{
    m_tail->AddRef();
    m_tailView->AddRef();
    stream_swap(m_tail, m_tailView, m_tailTop, old_surface, old_view);
}

void CTexture::season_adopt(gvk::Resource* base, gvk::ShaderResourceView* base_view, bool tail, u32 whole_w,
    u32 whole_h, bool no_levels, u32 mem, gvk::Resource* chain, gvk::ShaderResourceView* chain_view, u32 chain_top, bool pinned,
    gvk::Resource*& old_surface, gvk::ShaderResourceView*& old_view, gvk::Resource*& old_tail,
    gvk::ShaderResourceView*& old_tail_view)
{
    old_surface = pSurface;
    old_view = m_pSRView;
    old_tail = m_tail;
    old_tail_view = m_tailView;
    flags.MemoryUsage = mem;
    if (tail)
    {
        // As Load holds it: the tail twice when it is bound too.
        m_wholeWidth = whole_w;
        m_wholeHeight = whole_h;
        m_fullTop = std::max(whole_w, whole_h);
        gvk::Texture2DDesc d;
        static_cast<gvk::Texture2D*>(base)->GetDesc(&d);
        m_tailTop = std::max(d.Width, d.Height);
        m_tail = base;
        m_tailView = base_view;
        m_noLevels = no_levels;
        if (chain)
        {
            pSurface = chain;
            m_pSRView = chain_view;
            m_residentTop.store(chain_top, std::memory_order_relaxed);
        }
        else
        {
            base->AddRef();
            base_view->AddRef();
            pSurface = base;
            m_pSRView = base_view;
            m_residentTop.store(m_tailTop, std::memory_order_relaxed);
        }
        m_stream.store(pinned && chain ? 0 : 1, std::memory_order_relaxed);
    }
    else
    {
        m_tail = nullptr;
        m_tailView = nullptr;
        m_noLevels = false;
        pSurface = base;
        m_pSRView = base_view;
        m_stream.store(0, std::memory_order_relaxed);
        if (chain)
        {
            chain_view->Release();
            chain->Release();
        }
    }
    desc_cache = nullptr;
    m_streamSince = Device.dwTimeGlobal;
    m_needMs.store(Device.dwTimeGlobal, std::memory_order_relaxed);
}

void CTexture::stream_want(u32 top) const
{
    const u64 frame = u64(Device.dwFrame) << 32;
    u64 w = m_want.load(std::memory_order_relaxed);
    for (;;)
    {
        const u64 same = (w & ~u64(0xffffffffu)) == frame;
        if (same && u32(w) >= top)
            return;
        if (m_want.compare_exchange_weak(w, frame | top, std::memory_order_relaxed))
            return;
    }
}

void CTexture::apply_normal(CBackend& cmd_list, u32 dwStage) const
{
    Apply(cmd_list, dwStage);
}

void CTexture::set_slice(int slice)
{
    gvk::ShaderResourceView* sliceView = (slice < 0) ? srv_all : srv_per_slice[slice];
    if (curr_slice == slice && m_pSRView == sliceView)
        return;

    m_pSRView = sliceView;
    curr_slice = slice;
    textureSliceEpoch.fetch_add(1, std::memory_order_relaxed);
}

u32 CTexture::get_slice_epoch() { return textureSliceEpoch.load(std::memory_order_relaxed); }

void CTexture::Preload()
{
    m_bumpmap = RImplementation.Resources->m_textures_description.GetBumpName(cName);
    m_material = RImplementation.Resources->m_textures_description.GetMaterial(cName);
}

bool CTexture::load_media(DaMediaKind kind, pcstr fn)
{
    // Two threads may load one texture at once (a batch worker and a frame): the second takes the first's
    // video rather than leave it running behind.
    static std::mutex guard;
    std::lock_guard lock(guard);
    if (pMedia)
        return true;
    pMedia = CDaMediaSource::Open(kind, fn);
    if (!pMedia)
        return false;

    // a dynamic surface the frames are written into, the first one from the start
    gvk::Texture2DDesc desc{};
    desc.Width = pMedia->Width();
    desc.Height = pMedia->Height();
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DYNAMIC;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = gvk::CPU_ACCESS_WRITE;
    gvk::SubresourceData first{ pMedia->Pixels(), desc.Width * 4, 0 };
    gvk::Texture2D* texture = nullptr;
    if (FAILED(HW.pDevice->CreateTexture2D(&desc, &first, &texture)))
    {
        Msg("! [media] %s: no %ux%u texture for it", fn, desc.Width, desc.Height);
        xr_delete(pMedia);
        return false;
    }
    pSurface = texture;
    flags.MemoryUsage = desc.Width * desc.Height * 4;
    CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
    Msg("* [media] %s: %ux%u, %s", fn, desc.Width, desc.Height,
        kind == DaMediaKind::Gif ? "GIF" : (kind == DaMediaKind::Picture ? "picture" : "video"));
    return true;
}

void CTexture::Load()
{
    // Its file may be on its way: it is not waited for.
    if (!flags.bLoaded && m_filePending.exchange(false, std::memory_order_relaxed))
        da_texture_stream_forget(this);
    flags.bLoaded = true;
    desc_cache = nullptr;
    if (pSurface)
        return;

    flags.bUser = false;
    flags.MemoryUsage = 0;
    if (0 == xr_stricmp(cName.c_str(), "$null"))
        return;
    // we need to check only the beginning of the string,
    // so let's use strncmp instead of strstr.
    if (0 == strncmp(cName.c_str(), "$user$", sizeof("$user$") - 1))
    {
        flags.bUser = true;
        return;
    }

    const Hitches::Scope work(Hitches::Work::Texture, cName.c_str());
    Preload();

    bool bCreateView = true;

    // A video, a GIF or a sequence before a picture; a mod's loose file before the game's archived one.
    string_path fn;
    const DaMediaKind media = da_media_resolve(cName.c_str(), fn);
    if ((media == DaMediaKind::Gif || media == DaMediaKind::Video || media == DaMediaKind::Picture) && load_media(media, fn))
    {
        // the frames go into a surface of its own (apply_media)
    }
    else if (media == DaMediaKind::Theora)
    {
        // AVI
        pTheora = xr_new<CTheoraSurface>();
        m_play_time = 0xFFFFFFFF;

        if (!pTheora->Load(fn))
        {
            xr_delete(pTheora);
            FATAL("Can't open video stream");
        }
        else
        {
            flags.MemoryUsage = pTheora->Width(true) * pTheora->Height(true) * 4;
            pTheora->Play(TRUE, da_media_time());

            // Now create texture
            gvk::Texture2D* pTexture = nullptr;
            u32 _w = pTheora->Width(false);
            u32 _h = pTheora->Height(false);

            gvk::Texture2DDesc desc;
            desc.Width = _w;
            desc.Height = _h;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Usage = gvk::USAGE_DYNAMIC;
            desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = gvk::CPU_ACCESS_WRITE;
            desc.MiscFlags = 0;
            HRESULT hrr = HW.pDevice->CreateTexture2D(&desc, nullptr, &pTexture);

            pSurface = pTexture;
            if (FAILED(hrr))
            {
                FATAL("Invalid video stream");
                R_CHK(hrr);
                xr_delete(pTheora);
                pSurface = nullptr;
                m_pSRView = nullptr;
            }
            else
            {
                CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
            }
        }
    }
    else if (media == DaMediaKind::Avi)
    {
        // AVI
        pAVI = xr_new<CAviPlayerCustom>();

        if (!pAVI->Load(fn))
        {
            xr_delete(pAVI);
            FATAL("Can't open video stream");
        }
        else
        {
            flags.MemoryUsage = pAVI->m_dwWidth * pAVI->m_dwHeight * 4;

            // Now create texture
            gvk::Texture2D* pTexture = nullptr;
            gvk::Texture2DDesc desc;
            desc.Width = pAVI->m_dwWidth;
            desc.Height = pAVI->m_dwHeight;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Usage = gvk::USAGE_DYNAMIC;
            desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = gvk::CPU_ACCESS_WRITE;
            desc.MiscFlags = 0;
            HRESULT hrr = HW.pDevice->CreateTexture2D(&desc, nullptr, &pTexture);

            pSurface = pTexture;
            if (FAILED(hrr))
            {
                FATAL("Invalid video stream");
                R_CHK(hrr);
                xr_delete(pAVI);
                pSurface = nullptr;
                m_pSRView = nullptr;
            }
            else
            {
                CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
            }
        }
    }
    else if (media == DaMediaKind::Sequence)
    {
        // Sequence
        string256 buffer;
        IReader* _fs = FS.r_open(fn);

        flags.seqCycles = FALSE;
        _fs->r_string(buffer, sizeof(buffer));
        if (0 == xr_stricmp(buffer, "cycled"))
        {
            flags.seqCycles = TRUE;
            _fs->r_string(buffer, sizeof(buffer));
        }
        u32 fps = atoi(buffer);
        seqMSPF = 1000 / fps;

        while (!_fs->eof())
        {
            _fs->r_string(buffer, sizeof(buffer));
            _Trim(buffer);
            if (buffer[0])
            {
                // Load another texture
                u32 mem = 0;
                pSurface = RImplementation.texture_load(buffer, mem);
                if (pSurface)
                {
                    seqDATA.push_back(pSurface);
                    m_seqSRView.push_back(0);
                    HW.pDevice->CreateShaderResourceView(seqDATA.back(), nullptr, &m_seqSRView.back());
                    flags.MemoryUsage += mem;
                }
            }
        }
        pSurface = nullptr;
        FS.r_close(_fs);
    }
    else
    {
        // Normal texture: a world texture loads its tail, its whole chain once a pass binds it (da_texture_stream.h).
        u32 mem = 0;
        DaTextureTail tail{da_texture_streams(cName.c_str()) ? da_texture_tail_top : 0u};
        tail.placeholder = true;
        pSurface = RImplementation.texture_load(cName.c_str(), mem, &tail);

        // Calc memory usage and preload into vid-mem
        if (pSurface)
        {
            flags.MemoryUsage = mem;
            CHK_DX(HW.pDevice->CreateShaderResourceView(pSurface, nullptr, &m_pSRView));
            if (tail.tail)
            {
                // The tail is held twice: as the bound chain and as the texture's own, which stays while larger
                // chains come and go.
                m_wholeWidth = tail.width;
                m_wholeHeight = tail.height;
                m_fullTop = std::max(tail.width, tail.height);
                gvk::Texture2DDesc d;
                static_cast<gvk::Texture2D*>(pSurface)->GetDesc(&d);
                m_tailTop = std::max(d.Width, d.Height);
                m_tail = pSurface;
                m_tailView = m_pSRView;
                m_noLevels = tail.whole_only;
                m_tail->AddRef();
                m_tailView->AddRef();
                m_residentTop.store(m_tailTop, std::memory_order_relaxed);
                m_askedTop.store(0, std::memory_order_relaxed);
                m_stream.store(1, std::memory_order_relaxed);
            }
        }
    }

    // The name the video memory census reports (and the debug layer's name of the image).
    if (pSurface)
        pSurface->SetDebugName(cName.c_str());

    PostLoad();
}

void CTexture::Unload()
{
#ifdef DEBUG
    string_path msg_buff;
    xr_sprintf(msg_buff, sizeof(msg_buff), "* Unloading texture [%s] pSurface RefCount =", cName.c_str());
    _SHOW_REF(msg_buff, pSurface);
#endif // DEBUG

    flags.bLoaded = FALSE;
    da_texture_stream_unloaded();
    m_askedTop.store(0, std::memory_order_relaxed);
    if (m_stream.load(std::memory_order_relaxed) || m_tail || m_filePending.load(std::memory_order_relaxed))
    {
        da_texture_stream_forget(this);
        m_filePending.store(false, std::memory_order_relaxed);
        m_noLevels = false;
        m_stream.store(0, std::memory_order_relaxed);
        _RELEASE(m_tailView);
        _RELEASE(m_tail);
    }
    release_surface_views();
    release_alt_surface();
    if (!seqDATA.empty())
    {
        for (u32 I = 0; I < seqDATA.size(); I++)
        {
            _RELEASE(seqDATA[I]);
            _RELEASE(m_seqSRView[I]);
        }
        seqDATA.clear();
        m_seqSRView.clear();
        pSurface = nullptr;
    }

    _RELEASE(pSurface);

    desc_cache = nullptr;
    flags.MemoryUsage = 0;

    xr_delete(pAVI);
    xr_delete(pTheora);
    xr_delete(pMedia);

    bind = MakeDelegate<&CTexture::apply_load>(this);
}

void CTexture::desc_update()
{
    desc_cache = pSurface;
    if (pSurface)
    {
        gvk::ResourceDimension type;
        pSurface->GetType(&type);
        if (gvk::RESOURCE_DIMENSION_TEXTURE2D == type)
        {
            gvk::Texture2D* T = (gvk::Texture2D*)pSurface;
            T->GetDesc(&desc);
            m_width = desc.Width;
            m_height = desc.Height;
            // A streamed texture tells the size of its whole chain, whatever is bound.
            if (m_stream.load(std::memory_order_relaxed))
            {
                m_width = m_wholeWidth;
                m_height = m_wholeHeight;
            }
        }
    }
}

gvk::Usage CTexture::GetUsage()
{
    gvk::Usage res = gvk::USAGE_DEFAULT;

    if (pSurface)
    {
        gvk::ResourceDimension type;
        pSurface->GetType(&type);
        switch (type)
        {
        case gvk::RESOURCE_DIMENSION_TEXTURE1D:
        {
            gvk::Texture1D* T = (gvk::Texture1D*)pSurface;
            gvk::Texture1DDesc descr;
            T->GetDesc(&descr);
            res = descr.Usage;
        }
        break;

        case gvk::RESOURCE_DIMENSION_TEXTURE2D:
        {
            gvk::Texture2D* T = (gvk::Texture2D*)pSurface;
            gvk::Texture2DDesc descr;
            T->GetDesc(&descr);
            res = descr.Usage;
        }
        break;

        case gvk::RESOURCE_DIMENSION_TEXTURE3D:
        {
            gvk::Texture3D* T = (gvk::Texture3D*)pSurface;
            gvk::Texture3DDesc descr;
            T->GetDesc(&descr);
            res = descr.Usage;
        }
        break;

        default: VERIFY(!"Unknown texture format???");
        }
    }

    return res;
}

void CTexture::video_Play(BOOL looped, u32 _time)
{
    if (pTheora)
        pTheora->Play(looped, (_time != 0xFFFFFFFF) ? (m_play_time = _time) : da_media_time());
}

void CTexture::video_Pause(BOOL state) const
{
    if (pTheora)
        pTheora->Pause(state);
}

void CTexture::video_Stop() const
{
    if (pTheora)
        pTheora->Stop();
}

BOOL CTexture::video_IsPlaying() const
{
    return (pTheora) ? pTheora->IsPlaying() : FALSE;
}
} // namespace xray::render
