#pragma once

namespace gvk
{
namespace impl
{
class TransientHeap;
}
using impl::TransientHeap;
} // namespace gvk

namespace xray::render
{
class FrameMemory;
enum class FrameTarget : u8;

// The share of a heap a target lies in (FrameMemory.h); without a heap its memory is its own.
struct TargetPlace
{
    gvk::TransientHeap* heap = nullptr;
    u64 offset = 0;
};

//////////////////////////////////////////////////////////////////////////
class CRT : public xr_resource_named
{
public:
    enum : u32 // extends xr_resource_flagged flags
    {
        /*RF_REGISTERED = xr_resource_flagged::RF_REGISTERED,*/
        CreateUAV = 1 << 1, // Self descriptive.
        CreateSurface = 1 << 2, // Creates depth-stencil or offscreen plain surface instead of texture.
        CreateBase = 1 << 3, // Creates basic RTV from backbuffer or DSV (depending on format)
        // A chain of mip levels, their count in the bits from MipsShift (the target view is level 0's; the trees'
        // billboard atlas, whose levels the bake writes).
        CreateMips = 1 << 4,
        MipsShift = 8,
    };

    CRT() = default;
    ~CRT();
    void create(LPCSTR Name, u32 w, u32 h, gvk::LegacyFormat f, u32 SampleCount = 1, u32 slices_num = 1, Flags32 flags = {},
        const TargetPlace& place = {});
    void destroy();
    void reset_begin();
    void reset_end();
    BOOL valid() { return !!pTexture; }

    void set_slice_read(int slice);
    void set_slice_write(u32 context_id, int slice);

    // Two targets of one shape exchange their images, each keeping its name: what was drawn into one is read under the
    // other's name, and nothing is copied. Neither stays bound to the list.
    void swap_surface(CBackend& cmd_list, CRT& other);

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
    // A target of a part of the frame, in the memory such targets share; none where the renderer has no use for it.
    void create(const FrameMemory& memory, FrameTarget target);
    void destroy() { _set(nullptr); }
};
using ref_rt = resptr_core<CRT, resptrcode_crt>;

} // namespace xray::render
