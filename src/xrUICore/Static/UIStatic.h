#pragma once
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/Lines/UILines.h"

class CUIFrameWindow;
class CLAItem;
class CUIXml;

struct lanim_cont
{
    const CLAItem* m_lanim;
    float m_lanim_start_time;
    float m_lanim_delay_time;
    Flags8 m_lanimFlags;
    void set_defaults();
};

struct lanim_cont_xf : public lanim_cont
{
    Fvector2 m_origSize;
    void set_defaults();
};

// A module's screen stands under the menus now: their own backgrounds are not drawn.
extern bool g_ui_backdrop_replaced;

class CUIStatic : public CUIWindow, public ITextureOwner, public CUILightAnimColorConrollerImpl
{
    friend class CUIXmlInitBase;

private:
    using inherited = CUIWindow;
    lanim_cont_xf m_lanim_xform;
    void EnableHeading_int(bool b) { Change(m_bHeading, b); }

public:
    CUIStatic(pcstr window_name);
    ~CUIStatic() override;

    void Draw() override;
    void Update() override;
    void OnFocusLost() override;

    xr_string Spoken() const override;
    virtual pcstr GetText() const { return const_cast<CUIStatic*>(this)->TextItemControl()->GetText(); }
    virtual void SetText(pcstr txt) { TextItemControl()->SetText(txt); }
    virtual void SetTextST(pcstr txt) { TextItemControl()->SetTextST(txt); }
    void SetFont(CGameFont* F) override { TextItemControl()->SetFont(F); }
    CGameFont* GetFont() override { return TextItemControl()->GetFont(); }

    u32 GetTextColor() { return TextItemControl()->GetTextColor(); }
    void SetTextColor(u32 color) { TextItemControl()->SetTextColor(color); }

    void SetTextComplexMode(bool mode = true) { TextItemControl()->SetTextComplexMode(mode); }
    void SetTextAlignment(ETextAlignment al) { TextItemControl()->SetTextAlignment(al); }
    void SetVTextAlignment(EVTextAlignment al) { TextItemControl()->SetVTextAlignment(al); }
    void SetEllipsis(bool mode) { TextItemControl()->SetEllipsis(mode); }
    void SetCutWordsMode(bool mode) { TextItemControl()->SetCutWordsMode(mode); }
    void SetTextOffset(float x, float y) { TextItemControl()->SetTextOffset({x, y}); }

    virtual void CreateShader(LPCSTR tex, LPCSTR sh = "hud" DELIMITER "default");
    ui_shader& GetShader() { return m_UIStaticItem.GetShader(); };
    void SetTextureColor(u32 color) override { m_UIStaticItem.SetTextureColor(color); }
    u32 GetTextureColor() const override { return m_UIStaticItem.GetTextureColor(); }
    void SetTextureRect(const Frect& r) override { m_UIStaticItem.SetTextureRect(r); }
    const Frect& GetTextureRect() const override { return m_UIStaticItem.GetTextureRect(); }
    bool InitTexture(pcstr texture, bool fatal = true) override;
    bool InitTextureEx(pcstr texture, pcstr shader = "hud" DELIMITER "default", bool fatal = true) override;
    CUIStaticItem* GetStaticItem() { return &m_UIStaticItem; }
    // Corner radius in screen pixels. A UI overlay can only paint over the corners, never cut
    // them, so anything that needs the background to show through has to drop the quad and
    // rasterise a rounded outline instead. Zero keeps the plain quad path.
    void SetTextureRounding(float radius) { Change(m_textureRounding, radius); }
    float GetTextureRounding() const { return m_textureRounding; }
    void SetTextureRect_script(Frect* pr) { m_UIStaticItem.SetTextureRect(*pr); }
    const Frect* GetTextureRect_script() { return &m_UIStaticItem.GetTextureRect(); }
    void SetHeadingPivot(const Fvector2& p, const Fvector2& offset, bool fixedLT)
    {
        m_UIStaticItem.SetHeadingPivot(p, offset, fixedLT);
    }
    void ResetHeadingPivot() { m_UIStaticItem.ResetHeadingPivot(); }
    virtual void SetTextureOffset(float x, float y)
    {
        Change(m_TextureOffset.x, x);
        Change(m_TextureOffset.y, y);
    }
    Fvector2 GetTextureOffeset() const { return m_TextureOffset; }
    // Stands under a menu: gives way to a module's screen while g_ui_backdrop_replaced says so.
    void MarkBackdrop() { m_bBackdrop = true; }
    void TextureOn() { Change(m_bTextureEnable, true); }
    void TextureOff() { Change(m_bTextureEnable, false); }
    // own
    void SetXformLightAnim(LPCSTR lanim, bool bCyclic);
    void ResetXformAnimation(u32 since = Device.dwTimeContinual);

    virtual void DrawTexture();
    virtual void DrawText();

    float HeightOfText();
    void AdjustHeightToText();
    void AdjustWidthToText();

    void SetShader(const ui_shader& sh);
    CUIStaticItem& GetUIStaticItem() { return m_UIStaticItem; }
    void SetStretchTexture(bool stretch_texture) override { Change(m_bStretchTexture, stretch_texture); }
    bool GetStretchTexture() override { return m_bStretchTexture; }
    void SetHeading(float f) { Change(m_fHeading, f); }
    float GetHeading() { return m_fHeading; }
    bool Heading() { return m_bHeading; }
    void EnableHeading(bool b) { Change(m_bHeading, b); }
    void SetConstHeading(bool b) { m_bConstHeading = b; };
    bool GetConstHeading() { return m_bConstHeading; }
    void ColorAnimationSetTextureColor(u32 color, bool only_alpha) override;
    void ColorAnimationSetTextColor(u32 color, bool only_alpha) override;

    pcstr GetDebugType() override { return "CUIStatic"; }
    void FillDebugInfo() override;

protected:
    void ColorAnimationPlays(bool plays) override { StayAwake(plays, awColor); }
    u32 ShapeTint() const override { return GetTextureColor(); }

    CUILines* m_pTextControl{};

    CUIStaticItem m_UIStaticItem;
    Fvector2 m_TextureOffset;
    float m_textureRounding{};
    bool m_bStretchTexture{};
    bool m_bTextureEnable{ true };
    bool m_bBackdrop{};
    // a window's own picture under the menu: a veil stands in its place over a module's screen
    bool m_bWindowBackdrop{};

    void DrawRoundedTexture(const Frect& rect);

    bool m_bHeading{};
    bool m_bConstHeading{};
    float m_fHeading{};

public:
    CUILines* TextItemControl();
    shared_str m_stat_hint_text;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow);
};
