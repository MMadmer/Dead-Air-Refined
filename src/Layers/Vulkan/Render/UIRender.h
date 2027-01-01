#pragma once

#include "Include/xrRender/UIRender.h"
#include "ui_stream.h"

namespace xray::render
{
class CUIShader;

class CUIRender : public IUIRender
{
public:
    void CreateUIGeom() override;
    void DestroyUIGeom() override;

    void SetScissor(const Irect* rect) override;
    void SetWorld(const Fmatrix& M) override;

    void DrawQuads(IUIShader& shader, std::span<const UIVertex> corners, ePointType type) override;
    void DrawLines(IUIShader& shader, std::span<const UIVertex> ends, ePointType type) override;
    void DrawShapes(IUIShader& shader, std::span<const UIShapeQuad> shapes) override;
    Picture DrawModelPicture(const UIModelPicture& model, const Irect& rect, bool upright, u32 color) override;

    u32 MakeSurface() override;
    void DropSurface(u32 surface) override;
    bool OpenSurface(u32 surface) override;
    void CloseSurface() override;
    UIMark Mark() const override;
    void Take(const UIMark& from, const UIMark& to) override;
    bool ShowSurface(u32 surface) override;
    u32 SurfaceDiffers(u32 surface) const override;

    u32 MakeMotion() override { return m_motions.Make(); }
    void DropMotion(u32 motion) override { m_motions.Drop(motion); }
    void SetMotion(u32 motion, const UIMotion& value) override { m_motions.Set(motion, value); }
    void BeginMotion(u32 motion) override;
    void EndMotion() override;

    UIDrawStats TakeStats() override { return std::exchange(m_stats, {}); }

    bool MakePages(pcstr name, u32 side, u32 count) override;
    void UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels) override;

    LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name) override;

    // Draws what was given and the surfaces shown, in their order, into the current target. The renderer calls it wherever
    // the interface hands the frame back and before anything else draws into the interface's target.
    void Flush();
    // While on, the alpha of the frame gathers how much of it the interface covers (da_framegen_interface).
    void KeepCoverage(bool on) { m_coverage = on; }
    // Between frames: surfaces nobody shows give their memory back.
    void ForgetSurfaces();

private:
    // The plane of pttLIT and the camera that sees it.
    struct Plane
    {
        Fmatrix world, view, project;
    };

    struct Pages
    {
        shared_str name;
        ref_texture texture;
        gvk::Texture2D* surface{};
        u32 count{};
    };

    // The shaders of a stream's commands, by the pointers these hold.
    class Shaders
    {
        xr_unordered_map<const void*, ref_shader> m_held;
        const void* m_last{};
        size_t m_limit{64};

    public:
        const void* Hold(const ref_shader& shader);
        // Lets go of those no command names, now and then.
        void Thin(const UIStream& stream);
        void Clear();
    };

    // Vertices of one sort in memory of their own, written when the surface changes. The frames still on the card keep
    // the old piece until they are done: a dynamic buffer is made anew under each writing.
    struct Vertices
    {
        gvk::Buffer* buffer{};
        u32 room{}; // in bytes
        ref_geom geometry;

        template <class Vertex>
        Vertex* Write(u32 count, u32 format);
        void Done();
        void Release();
    };

    struct Surface
    {
        UIStream drawn, held; // what it shows, and what it showed before it was opened
        UIOrder order;        // of what is drawn
        Shaders shaders;
        Vertices corners, shapes;
        xr_vector<u32> motions;  // its commands name
        xr_vector<u32> pictures; // of items, kept while it shows them
        u32 joined{};            // UIMotions::Changes of the time the order was made
        u32 shown_ms{};
        bool taken{}, whole{}, changed{};
    };

    // What Flush draws one after another: a surface, or a part of what was given with none open.
    struct Layer
    {
        u32 surface;
        u32 from, to;
    };

    UIStream& Stream() { return m_open ? m_surfaces[m_open - 1]->drawn : m_loose; }
    UICommand Command(const CUIShader& shader, UIDrawList::Kind kind);
    // False when the scissor leaves nothing of it.
    bool Cut(UICommand& command, const UIDrawList::Bounds& bounds) const;
    void DrawVertices(
        const CUIShader& shader, std::span<const UIVertex> vertices, UIDrawList::Kind kind, ePointType type, u32 picture = 0);
    void Empty(Surface& surface);
    void EndLoose();
    void Join(Surface& surface);

    struct State;
    void Prepare(State& state, const UIStream& stream, const UIOrder::Call& call);
    void DrawLoose(State& state, u32 from, u32 to);
    void DrawSurface(State& state, Surface& surface);

    ref_geom hGeom_TL;
    ref_geom hGeom_LIT;
    ref_geom hGeom_Shape;

    UIStream m_loose; // of this frame
    UIOrder m_loose_order;
    Shaders m_loose_shaders;
    u32 m_loose_given{}; // its commands that stand in the layers
    xr_vector<Layer> m_layers;
    xr_vector<std::unique_ptr<Surface>> m_surfaces;
    u32 m_open{};

    UIMotions m_motions;
    xr_vector<u32> m_around; // the motions begun, the last one innermost
    u32 m_motion{}, m_cut_motion{};

    xr_vector<Plane> m_planes;
    xr_vector<Pages> m_pages;

    Irect m_scissor{};
    bool m_clipped{};
    bool m_coverage{};
    UIDrawStats m_stats;
};

extern CUIRender UIRenderImpl;
} // namespace xray::render
