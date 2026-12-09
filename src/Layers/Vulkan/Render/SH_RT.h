#pragma once

namespace xray::render::RENDER_NAMESPACE
{
//////////////////////////////////////////////////////////////////////////
class CRT : public xr_resource_named
{
public:
    enum : u32 // extends xr_resource_flagged flags
    {
        /*RF_REGISTERED = xr_resource_flagged::RF_REGISTERED,*/
        CreateUAV = 1 << 1, // Self descriptive. DX11-specific.
        CreateSurface = 1 << 2, // Creates depth-stencil or offscreen plain surface instead of texture. DX9-specific.
        CreateBase = 1 << 3, // Creates basic RTV from backbuffer or DSV (depending on format)
        // A chain of mip levels, their count in the bits from MipsShift (the target view is level 0's; the trees'
        // billboard atlas, whose levels the bake writes). DX11-specific.
        CreateMips = 1 << 4,
        MipsShift = 8,
    };

    CRT() = default;
    ~CRT();
    void create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount = 1, u32 slices_num = 1, Flags32 flags = {});
    void destroy();
    void reset_begin();
    void reset_end();
    BOOL valid() { return !!pTexture; }

    void set_slice_read(int slice);
    void set_slice_write(u32 context_id, int slice);

    void resolve_into(CRT& destination) const; // only RTs with same format supported

public:
    gvk::Texture2D* pSurface{};
    gvk::RenderTargetView* pRT{};
    gvk::DepthStencilView* pZRT[R__NUM_CONTEXTS]{};
    gvk::DepthStencilView* dsv_all{};
    xr_vector<gvk::DepthStencilView*> dsv_per_slice;
    gvk::UnorderedAccessView* pUAView{};

    ref_texture pTexture;

    u32 dwWidth{};
    u32 dwHeight{};
    gvk::LegacyFormat fmt{};
    u32 sampleCount{};
    u32 n_slices{};

    u64 _order{};
};

struct resptrcode_crt : public resptr_base<CRT>
{
    void create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount = 1, Flags32 flags = {})
    {
        create(Name, w, h, f, SampleCount, 1, flags);
    }
    void create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount, u32 slices_num, Flags32 flags);
    void destroy() { _set(nullptr); }
};
typedef resptr_core<CRT, resptrcode_crt> ref_rt;

/*	//	DX10 cut
//////////////////////////////////////////////////////////////////////////
class		CRTC	:	public xr_resource_named	{
public:
    IDirect3DCubeTexture9*	pSurface;
    IDirect3DSurface9*		pRT[6];
    ref_texture				pTexture;

    u32						dwSize;
    gvk::LegacyFormat				fmt;

    u64						_order;

    CRTC					();
    ~CRTC					();

    void				create			(LPCSTR name, u32 size, gvk::LegacyFormat f);
    void				destroy			();
    void				reset_begin		();
    void				reset_end		();
    IC BOOL				valid			()	{ return !pTexture; }
};
struct 		resptrcode_crtc	: public resptr_base<CRTC>
{
    void				create			(LPCSTR Name, u32 size, gvk::LegacyFormat f);
    void				destroy			()	{ _set(NULL);		}
};
typedef	resptr_core<CRTC,resptrcode_crtc>		ref_rtc;
*/
} // namespace xray::render::RENDER_NAMESPACE
