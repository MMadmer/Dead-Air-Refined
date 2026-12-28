#pragma once

#include "UIWindow.h"

class CUIStatic;
class UIQuads;

class CUIFrameWindow : public CUIWindow, public ITextureOwner
{
    using inherited = CUIWindow;

public:
    CUIFrameWindow(pcstr window_name);

    void SetTextureRect(const Frect& r) override{};
    const Frect& GetTextureRect() const override { return m_tex_rect[fmBK]; }
    void SetWndSize(const Fvector2& size) override;

    void SetTextureColor(u32 color) override { Change(m_texture_color, color); }
    u32 GetTextureColor() const override { return m_texture_color; }
    u32 ShapeTint() const override { return GetTextureColor(); }
    bool InitTexture(pcstr texture, bool fatal = true) override;
    bool InitTextureEx(pcstr texture, pcstr shader, bool fatal = true) override;

    void SetStretchTexture(bool stretch) override {}
    bool GetStretchTexture() override { return false; };
    void Draw() override;

    CUIStatic* GetTitleText(bool create_on_demand = false);

    pcstr GetDebugType() override { return "CUIFrameWindow"; }

protected:

    enum EFramePart
    {
        fmBK = 0,
        fmL,
        fmR,
        fmT,
        fmB,
        fmLT,
        fmRB,
        fmRT,
        fmLB,
        fmMax
    };

    ui_shader m_shader;
    Frect m_tex_rect[fmMax];
    u32 m_texture_color;
    bool m_bTextureVisible;

    CUIStatic* m_title_text{};

    void DrawElements();
    bool get_points(Frect const& r, int i, Fvector2& LTp, Fvector2& RBp, Fvector2& LTt, Fvector2& RBt);
    void draw_tile_line(UIQuads& quads, Frect rect, int i, bool b_horz, Fvector2 const& ts);
    void draw_tile_rect(UIQuads& quads, Frect rect, int i, Fvector2 const& ts);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow);
};
