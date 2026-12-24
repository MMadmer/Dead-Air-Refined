#pragma once

#include "Include/xrRender/UIRender.h"
#include "ui_draw_list.h"

namespace xray::render
{
class dxUIRender : public IUIRender
{
public:
    void CreateUIGeom() override;
    void DestroyUIGeom() override;

    void SetScissor(const Irect* rect) override;
    void SetWorld(const Fmatrix& M) override;

    void DrawQuads(IUIShader& shader, std::span<const UIVertex> corners, ePointType type) override;
    void DrawLines(IUIShader& shader, std::span<const UIVertex> ends, ePointType type) override;
    void DrawShapes(IUIShader& shader, std::span<const UIShapeQuad> shapes) override;
    bool DrawModelPicture(const UIModelPicture& model, const Irect& rect, bool upright, u32 color) override;

    bool MakePages(pcstr name, u32 side, u32 count) override;
    void UpdatePage(pcstr name, u32 page, const Irect& rect, std::span<const u32> texels) override;

    LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name) override;

    // Draws the list into the current target. The renderer calls it wherever the interface hands the frame back and
    // before anything else draws into the interface's target.
    void Flush();

private:
    // The plane of pttLIT and the camera that sees it.
    struct Plane
    {
        Fmatrix world, view, project;
    };
    // What a run draws with besides its key.
    struct RunState
    {
        ref_shader shader;
        Fvector4 rect, uv; // xms_ui_rect, xms_ui_uv
    };

    struct Pages
    {
        shared_str name;
        ref_texture texture;
        gvk::Texture2D* surface{};
        u32 count{};
    };

    void DrawVertices(const ref_shader& shader, std::span<const UIVertex> vertices, UIDrawList::Kind kind, ePointType type);
    void Record(const ref_shader& shader, UIDrawList::Key key, const UIDrawList::Bounds& bounds, u32 first, u32 count);
    void Study(const ref_shader& shader);
    void DrawRun(const UIDrawList::Run& run);

    ref_geom hGeom_TL;
    ref_geom hGeom_LIT;
    ref_geom hGeom_Shape;

    UIDrawList m_list;
    xr_vector<RunState> m_states; // of the list's runs
    xr_vector<UIVertex> m_vertices; // quads and lines
    xr_vector<UIShapeQuad> m_shapes;
    xr_vector<Plane> m_planes;

    xr_vector<Pages> m_pages;

    Irect m_scissor{};
    bool m_clipped{};

    ref_shader m_studied; // the shader the two answers below are about
    bool m_in_place{};    // it draws nowhere but between the corners it is given
    bool m_windowed{};    // it asks for the rectangle of the window it draws
};

extern dxUIRender UIRenderImpl;
} // namespace xray::render
