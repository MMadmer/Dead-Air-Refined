#pragma once

#include "xrAssets/Lane.h"
#include "xrCore/xr_resource.h"

class AviFilm;
class CTheoraSurface;
class CDaMediaSource;
enum class DaMediaKind;

namespace xray::render
{
struct DaTextureRequest;

class CTexture : public xr_resource_named
{
public:
    //	Since up to 128 unique textures are allowed,
    //	distance between enum values should be at least 128
    enum ResourceShaderType //	Don't change this since it's hardware-dependent
    {
        rstPixel = 0,
        // Default texture offset
        rstVertex = gvk::VERTEXTEXTURESAMPLER0,
        rstGeometry = rstVertex + 256,
        rstHull = rstGeometry + 256,
        rstDomain = rstHull + 256,
        rstCompute = rstDomain + 256,
        rstInvalid = rstCompute + 256
    };

    // The stage and the register a load id names.
    struct Slot
    {
        gvk::Stage stage;
        u32 index;
    };
    static Slot slot_of(u32 id)
    {
        VERIFY(id < rstInvalid);
        if (id < rstVertex)
            return {gvk::Stage::PS, id};
        constexpr gvk::Stage stages[]{
            gvk::Stage::VS, gvk::Stage::GS, gvk::Stage::HS, gvk::Stage::DS, gvk::Stage::CS};
        return {stages[(id - rstVertex) / 256], (id - rstVertex) % 256};
    }

public:
    void apply_load(CBackend& cmd_list, u32 stage);
    void apply_theora(CBackend& cmd_list, u32 stage);
    void apply_avi(CBackend& cmd_list, u32 stage) const;
    void apply_seq(CBackend& cmd_list, u32 stage);
    void apply_normal(CBackend& cmd_list, u32 stage) const;
    // a GIF or a video of da_media.h
    void apply_media(CBackend& cmd_list, u32 stage);
    bool load_media(DaMediaKind kind, pcstr fn);
    bool load_theora(pcstr fn);
    bool load_avi(pstr fn);
    bool make_film_surface(pcstr fn, u32 width, u32 height, const gvk::SubresourceData* first);

    void set_slice(int slice);

    void Preload();
    void Load();
    void PostLoad();
    void Unload();

    void surface_set(gvk::Resource* surf);
    [[nodiscard]] gvk::Resource* surface_get() const;

    [[nodiscard]] BOOL isUser() const
    {
        return flags.bUser;
    }

    u32 get_Width()
    {
        desc_enshure();
        return m_width;
    }

    u32 get_Height()
    {
        desc_enshure();
        return m_height;
    }

    void video_Sync(u32 _time) { m_play_time = _time; }
    void video_Play(BOOL looped, u32 _time = 0xFFFFFFFF);
    void video_Stop() const;
    [[nodiscard]] BOOL video_IsPlaying() const;

    CTexture();
    virtual ~CTexture();

    gvk::ShaderResourceView* get_SRView() const { return m_pSRView; }
    // The video memory of its surface.
    u64 VideoBytes() const;
    // Another value whenever the surface or the slice of any texture changed: a list bound before that is looked at again.
    static u32 view_epoch();

    ImTextureID GetImTextureID()
    {
        Pin();
        return reinterpret_cast<ImTextureID>(m_pSRView);
    }

    // Mip streaming (da_texture_stream.h). A consumer that keeps the view or the surface past a frame: the whole
    // chain, loaded now, and kept.
    void Pin();
    // A consumer that reads the view within this frame alone (a bake): the whole chain now; the stream takes it back
    // once it idles.
    void Ready();
    // A consumer that can wait: the chain from the mip of larger side `top` (the whole one without it) asked of the
    // stream; true once it is bound.
    bool Prepare(u32 top = u32(-1));
    // A consumer that knows of it ahead: its file asked of the stream, nothing of it before it has come; true once it is
    // loaded. A pass that binds it before that loads it there and then.
    bool LoadAhead(Assets::Priority priority = Assets::Priority::Announced);
    // The rays read it (the traced scene's tables): the bound chain never goes below the mip of larger side `top`.
    void stream_floor(u32 top) const;
    // The stream manager's swap, between frames: the chain of top mip side `top` takes the bound one's place, which is
    // handed out for release. The tail is the texture's own and stays.
    void stream_swap(gvk::Resource* surface, gvk::ShaderResourceView* view, u32 top, gvk::Resource*& old_surface,
        gvk::ShaderResourceView*& old_view);
    void stream_to_tail(gvk::Resource*& old_surface, gvk::ShaderResourceView*& old_view);
    // The new season's file, or its first one, between frames: `base` is its tail (`tail`, the whole chain `whole_w` x
    // `whole_h`) or its whole chain, `chain` the level above the tail that was bound (or null); `pinned` keeps the texture
    // out of the stream. The bound chain and the tail it replaces are handed out for release.
    void season_adopt(gvk::Resource* base, gvk::ShaderResourceView* base_view, bool tail, u32 whole_w, u32 whole_h,
        bool no_levels, u32 mem, gvk::Resource* chain, gvk::ShaderResourceView* chain_view, u32 chain_top, bool pinned,
        gvk::Resource*& old_surface, gvk::ShaderResourceView*& old_view, gvk::Resource*& old_tail,
        gvk::ShaderResourceView*& old_tail_view);
    // A picture file's surface (no video, GIF or sequence): what a season's change loads on the stream.
    [[nodiscard]] bool season_streams() const { return pSurface && !pAVI && !pTheora && !pMedia && seqDATA.empty(); }
    // The bound chain, as it is: no load, no pin, no reference (the stream manager, on the main thread).
    [[nodiscard]] gvk::Resource* stream_surface() const { return pSurface; }
    [[nodiscard]] bool stream_has_tail() const { return m_tail; }
    // A draw this frame needs the chain from the mip of larger side `top` (the scene's gathering, any thread).
    void stream_want(u32 top) const;
    // A level above the bound one, or of the first file on its way, is asked for unless one as large is already.
    void stream_ask(u32 top, Assets::Priority priority = Assets::Priority::Visible) const;

private:
    [[nodiscard]] BOOL desc_valid() const
    {
        return pSurface == desc_cache;
    }

    void desc_enshure()
    {
        // (The size of one that is on its way is known when it is here.)
        if (!flags.bLoaded && m_filePending.load(std::memory_order_relaxed))
            Load();
        if (!desc_valid())
            desc_update();
    }

    void desc_update();
    void Apply(CBackend& cmd_list, u32 dwStage) const;

    //	Class data
public: //	Public class members (must be encapsulated further)
    struct
    {
        u32 bLoaded : 1;
        u32 bUser : 1;
        u32 seqCycles : 1;
        u32 MemoryUsage : 28;
    } flags;

    Delegate<void(CBackend&, u32)> bind;

    // Binding advances a video and loads a texture not loaded yet: both belong to the immediate context's thread.
    bool bind_anywhere() const { return flags.bLoaded && !pAVI && !pTheora && !pMedia; }

    AviFilm* pAVI;
    CTheoraSurface* pTheora;
    CDaMediaSource* pMedia{};
    float m_material;
    shared_str m_bumpmap;

    union
    {
        u32 m_play_time; // sync theora time
        u32 seqMSPF; // Sequence data milliseconds per frame
    };

    int curr_slice{ -1 };
    // The frame a pass last bound it (the memory census's idle textures).
    mutable std::atomic<u32> m_bound_frame{0};
    // Mip streaming: 1 while its chain streams (0 not streamed, or pinned).
    std::atomic<u8> m_stream{0};
    // The new season's file or its first one is on its way (da_texture_stream_file): the stream loads nothing else for it.
    std::atomic<bool> m_filePending{false};
    // What it waits for (da_texture_stream.cpp, under the stream's lock).
    DaTextureRequest* m_request{};
    // A file without mips: its tail is a placeholder, and nothing lies between it and the whole chain.
    bool m_noLevels{false};
    // The larger side of the bound chain's top mip, of the whole chain's and of the tail's.
    std::atomic<u32> m_residentTop{0};
    u32 m_fullTop{};
    u32 m_tailTop{};
    // The level a pass asked for that no load has brought yet (0: none).
    mutable std::atomic<u32> m_askedTop{0};
    // What this frame's draws need, (frame << 32) | top.
    mutable std::atomic<u64> m_want{0};
    // The game clock (Device.dwTimeGlobal): a pass last bound it, a pass last needed the bound level, the level came.
    mutable std::atomic<u32> m_drawnMs{0};
    mutable std::atomic<u32> m_needMs{0};
    u32 m_streamSince{0};
    // The level the rays keep (stream_floor; 0: none).
    mutable std::atomic<u32> m_floorTop{0};

private:
    gvk::Resource* pSurface{};
    gvk::Resource* pTempSurface{};
    // Sequence data
    xr_vector<gvk::Resource*> seqDATA;

    // Description. Nought before the first load: that is how the interface knows to bind the texture for its size.
    u32 m_width{};
    u32 m_height{};
    gvk::Resource* desc_cache;
    gvk::Texture2DDesc desc{};

    void release_surface_views();
    void release_alt_surface();
    // The surface before the current one with its views, when that is a 2D render target or UAV (a ping-pong
    // partner the engine keeps alive anyway: the exposure pair, the VRS history): coming back to it swaps the
    // views back instead of making new ones every frame.
    gvk::Resource* m_altSurface{ nullptr };
    gvk::ShaderResourceView* m_altAll{ nullptr };
    xr_vector<gvk::ShaderResourceView*> m_altSlices;

    gvk::ShaderResourceView* m_pSRView{ nullptr };
    // A streamed texture's tail while its whole chain is bound, and the whole chain's top.
    gvk::Resource* m_tail{ nullptr };
    gvk::ShaderResourceView* m_tailView{ nullptr };
    u32 m_wholeWidth{};
    u32 m_wholeHeight{};
    gvk::ShaderResourceView* srv_all{ nullptr };
    xr_vector<gvk::ShaderResourceView*> srv_per_slice;
    // Sequence view data
    xr_vector<gvk::ShaderResourceView*> m_seqSRView;
};

struct resptrcode_texture : public resptr_base<CTexture>
{
    void create(LPCSTR _name);
    void create_unloaded(LPCSTR _name); // the wrapper alone: CTexture::LoadAhead or the first pass that binds it loads it
    void destroy() { _set(nullptr); }
    shared_str bump_get() { return _get()->m_bumpmap; }
    bool bump_exist() { return 0 != bump_get().size(); }
};

using ref_texture = resptr_core<CTexture, resptrcode_texture>;
} // namespace xray::render
