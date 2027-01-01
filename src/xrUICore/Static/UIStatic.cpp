#include "pch.hpp"
#include "Windows/UIWindow.h"
#include "UIStatic.h"

#include "UIQuads.h"
#include "XML/UITextureMaster.h"
#include "xrEngine/LightAnimLibrary.h"
#include "Lines/UILines.h"
#include "Include/xrRender/UIRender.h"
#include "Buttons/UIBtnHint.h"
#include "Cursor/UICursor.h"
#include "UIShape.h"

bool is_in2(const Frect& b1, const Frect& b2);

void lanim_cont::set_defaults()
{
    m_lanim = nullptr;
    m_lanim_start_time = -1.0f;
    m_lanim_delay_time = 0.0f;
    m_lanimFlags.zero();
}
void lanim_cont_xf::set_defaults()
{
    lanim_cont::set_defaults();
    m_origSize.set(0, 0);
}

CUIStatic::CUIStatic(pcstr window_name) : CUIWindow(window_name)
{
    m_TextureOffset.set(0.0f, 0.0f);
    m_lanim_xform.set_defaults();
    m_UIStaticItem.SetOwner(this);
}

CUIStatic::~CUIStatic()
{
    CUIButtonHint::Forget(this);
    xr_delete(m_pTextControl);
}

void CUIStatic::SetXformLightAnim(LPCSTR lanim, bool bCyclic)
{
    if (lanim && lanim[0] != 0)
        m_lanim_xform.m_lanim = LALib.FindItem(lanim);
    else
        m_lanim_xform.m_lanim = nullptr;

    m_lanim_xform.m_lanimFlags.zero();

    m_lanim_xform.m_lanimFlags.set(LA_CYCLIC, bCyclic);
    m_lanim_xform.m_origSize = GetWndSize();
    StayAwake(m_lanim_xform.m_lanim != nullptr, awShape);
}

bool CUIStatic::InitTexture(pcstr texture, bool fatal /*= true*/)
{
    return InitTextureEx(texture, "hud" DELIMITER "default", fatal);
}

bool g_ui_backdrop_replaced = false;

namespace
{
struct MenuBackdrops
{
    xr_string numbered, plain;
    s32 main_most;

    void Read(const Tuning::Section& in)
    {
        in(numbered, "numbered");
        in(main_most, "main_most");
        in(plain, "plain");
    }
};
const Tuning::Table<MenuBackdrops> g_menu_backdrops{"engine_menu_backdrops"};

// The pictures every window of the menu stands on: the game's `ui\ui_static_mm_back_<n>` (the main menu, the
// options, a new game, loading and saving, ...) and the 4:3 layouts' `ui\ui_background_new`. A module's screen
// stands under all of them, so the whole menu shows one screen. 0: none of them; 1: the main menu's own (its
// base, 00, and its picture, 01); 2: a window's own picture, which carried the dark the window's text is read on.
int MenuBackdrop(pcstr texture)
{
    constexpr std::string_view folder = "ui" DELIMITER;
    if (xr_strnicmp(texture, folder.data(), folder.size()))
        return 0;
    const pcstr name = texture + folder.size();
    const MenuBackdrops& menu = *g_menu_backdrops;
    if (!xr_strnicmp(name, menu.numbered.c_str(), menu.numbered.size()))
    {
        pcstr n = name + menu.numbered.size();
        if (!*n)
            return 0;
        for (pcstr c = n; *c; ++c)
            if (*c < '0' || *c > '9')
                return 0;
        return atoi(n) <= menu.main_most ? 1 : 2;
    }
    return !xr_stricmp(name, menu.plain.c_str()) ? 1 : 0;
}
} // namespace

void CUIStatic::CreateShader(const char* tex, const char* sh)
{
    m_UIStaticItem.CreateShader(tex, sh);
}

bool CUIStatic::InitTextureEx(pcstr texture, pcstr shader, bool /*fatal = true*/)
{
    LPCSTR res_shname = GEnv.UIRender->UpdateShaderName(texture, shader);
    if (m_UIStaticItem.Holds(texture, res_shname))
        return m_UIStaticItem.OfSheet();
    bool result = CUITextureMaster::InitTexture(texture, &m_UIStaticItem, res_shname);
    TakeLookOf(texture);

    switch (MenuBackdrop(texture))
    {
    case 2: m_bWindowBackdrop = true; [[fallthrough]];
    case 1: m_bBackdrop = true; break;
    default: break;
    }

    Fvector2 p = GetWndPos();
    m_UIStaticItem.SetPos(p.x, p.y);
    return result;
}

void CUIStatic::Draw()
{
    DrawTexture();
    inherited::Draw();
    DrawText();
}

void CUIStatic::DrawText()
{
    if (m_pTextControl)
    {
        if (!fsimilar(m_pTextControl->m_wndSize.x, GetWidth()) || !fsimilar(m_pTextControl->m_wndSize.y, GetHeight()))
        {
            m_pTextControl->m_wndSize = GetWndSize();
            m_pTextControl->ParseText(true);
        }

        Fvector2 p;
        GetAbsolutePos(p);
        m_pTextControl->Draw(p.x, p.y);
    }
}

#include "Include/xrRender/UIShader.h"

void CUIStatic::DrawTexture()
{
    if (m_bBackdrop && g_ui_backdrop_replaced)
    {
        // Over the screen a window's picture is the shade every window of the menu darkens it with (ui_theme.xml,
        // sys_shade); the main menu blurs the level under its windows (CMainMenu::OnFrame).
        if (m_bWindowBackdrop)
            if (const SUIShapeSkin* veil = UITheme::Skin("sys_shade"))
            {
                Frect rect;
                GetAbsoluteRect(rect);
                UIShape::Draw(rect, veil->looks[SUIShapeSkin::Normal]);
            }
        return;
    }

    // a skinned static draws its shape instead of its texture, and neither when the texture is off
    if (!m_bTextureEnable)
        SkipShapeSkin();
    else if (DrawShapeSkin())
        return;

    if (m_bTextureEnable && GetShader() && GetShader()->inited())
    {
        Frect rect;
        GetAbsoluteRect(rect);
        m_UIStaticItem.SetPos(rect.lt.x + m_TextureOffset.x, rect.lt.y + m_TextureOffset.y);

        if (m_bStretchTexture)
        {
            if (Heading())
            {
                if (m_UIStaticItem.GetFixedLTWhileHeading())
                {
                    const float t1 = rect.width();
                    const float t2 = rect.height();
                    rect.rb.y = rect.lt.y + t1;
                    rect.rb.x = rect.lt.x + t2;
                }
            }
            m_UIStaticItem.SetSize(Fvector2().set(rect.width(), rect.height()));
        }
        else
        {
            const Frect r = {{0.f, 0.f}, {m_UIStaticItem.GetTextureRect().width(), m_UIStaticItem.GetTextureRect().height()}};

            if (Heading())
            {
                const float t1 = rect.width();
                const float t2 = rect.height();
                rect.rb.y = rect.lt.y + t1;
                rect.rb.x = rect.lt.x + t2;
            }

            m_UIStaticItem.SetSize(Fvector2().set(r.width(), r.height()));
        }

        if (Heading())
        {
            m_UIStaticItem.Render(GetHeading());
        }
        else if (m_textureRounding > 0.0f)
            DrawRoundedTexture(rect);
        else
            m_UIStaticItem.Render();
    }
}

void CUIStatic::DrawRoundedTexture(const Frect& rect)
{
    Fvector2 ts{};
    GetShader()->GetBaseTextureResolution(ts);
    if (fis_zero(ts.x) || fis_zero(ts.y))
    {
        m_UIStaticItem.Render();
        return;
    }

    Fvector2 lt, rb;
    UI().ClientToScreenScaled(lt, rect.lt.x + m_TextureOffset.x, rect.lt.y + m_TextureOffset.y);
    UI().ClientToScreenScaled(rb, rect.rb.x + m_TextureOffset.x, rect.rb.y + m_TextureOffset.y);
    UI().AlignPixel(lt.x);
    UI().AlignPixel(lt.y);
    UI().AlignPixel(rb.x);
    UI().AlignPixel(rb.y);

    const float width = rb.x - lt.x;
    const float height = rb.y - lt.y;
    if (width <= 0.0f || height <= 0.0f)
        return;

    const float radius = _min(m_textureRounding, _min(width, height) * 0.5f);

    const Frect& tex = m_UIStaticItem.GetTextureRect();
    const Fvector2 uv_lt{ tex.lt.x / ts.x, tex.lt.y / ts.y };
    const Fvector2 uv_rb{ tex.rb.x / ts.x, tex.rb.y / ts.y };
    const u32 color = m_UIStaticItem.GetTextureColor();

    // Screen position carries straight over to a texture coordinate, so a vertex anywhere on the
    // rounded outline samples exactly what the plain quad would have sampled at that spot.
    const auto corner_at = [&](float x, float y) -> UIVertex
    {
        const float u = uv_lt.x + (x - lt.x) / width * (uv_rb.x - uv_lt.x);
        const float v = uv_lt.y + (y - lt.y) / height * (uv_rb.y - uv_lt.y);
        return {x, y, 0.0f, color, u, v};
    };

    constexpr u32 corner_segments = 6;
    constexpr u32 outline_size = (corner_segments + 1) * 4;
    UIVertex outline[outline_size + 1];

    const Fvector2 centers[4] = { { rb.x - radius, lt.y + radius }, { rb.x - radius, rb.y - radius },
        { lt.x + radius, rb.y - radius }, { lt.x + radius, lt.y + radius } };

    for (u32 i = 0; i < outline_size; ++i)
    {
        const u32 corner = i / (corner_segments + 1), step = i % (corner_segments + 1);
        const float angle = -PI_DIV_2 + PI_DIV_2 * float(corner) + PI_DIV_2 * float(step) / float(corner_segments);
        outline[i] = corner_at(centers[corner].x + radius * _cos(angle), centers[corner].y + radius * _sin(angle));
    }
    outline[outline_size] = outline[0];

    UIQuads quads;
    quads.Fan(corner_at((lt.x + rb.x) * 0.5f, (lt.y + rb.y) * 0.5f), outline);
    quads.Draw(GetShader(), UI().m_currentPointType);
}

void CUIStatic::Update()
{
    inherited::Update();
    // update light animation if defined
    UpdateColorAnimation();

    if (m_lanim_xform.m_lanim)
    {
        if (m_lanim_xform.m_lanim_start_time < 0.0f)
            ResetXformAnimation();

        float t = Device.dwTimeContinual / 1000.0f;

        if (m_lanim_xform.m_lanimFlags.test(LA_CYCLIC) ||
            (t - m_lanim_xform.m_lanim_start_time) * Device.time_factor() < m_lanim_xform.m_lanim->Length_sec())
        {
            u32 clr = m_lanim_xform.m_lanim->CalculateRGB((t - m_lanim_xform.m_lanim_start_time) / Device.time_factor());

            EnableHeading_int(true);
            float heading = (PI_MUL_2 / 255.0f) * color_get_A(clr);
            SetHeading(heading);

            float _value = (float)color_get_R(clr);

            float f_scale = _value / 64.0f;
            Fvector2 _sz;
            _sz.set(m_lanim_xform.m_origSize.x * f_scale, m_lanim_xform.m_origSize.y * f_scale);
            SetWndSize(_sz);
        }
        else
        {
            SetWndSize(m_lanim_xform.m_origSize);
            StayAwake(false, awShape);
        }
    }

    if (CursorOverWindow() && m_stat_hint_text.size() && g_statHint->Vacant() &&
        Device.dwTimeContinual > m_dwFocusReceiveTime + g_button_hint->after)
    {
        g_statHint->SetHintText(this, m_stat_hint_text.c_str());

        Fvector2 c_pos = GetUICursor().GetCursorPosition();
        const Frect vis_rect = UI().Room();

        // select appropriate position
        Frect r;
        r.set(0.0f, 0.0f, g_statHint->GetWidth(), g_statHint->GetHeight());
        r.add(c_pos.x, c_pos.y);

        r.sub(0.0f, r.height());
        if (false == is_in2(vis_rect, r))
            r.sub(r.width(), 0.0f);
        if (false == is_in2(vis_rect, r))
            r.add(0.0f, r.height());

        if (false == is_in2(vis_rect, r))
            r.add(r.width(), g_button_hint->lower);

        g_statHint->SetWndPos(r.lt);
    }
    if (g_statHint->Owner() == this)
        g_statHint->Draw_();
}

void CUIStatic::ResetXformAnimation(const u32 since)
{
    m_lanim_xform.m_lanim_start_time = since / 1000.0f;
    StayAwake(m_lanim_xform.m_lanim != nullptr, awShape);
}
void CUIStatic::SetShader(const ui_shader& sh) { m_UIStaticItem.SetShader(sh); }

CUILines* CUIStatic::TextItemControl()
{
    if (!m_pTextControl)
    {
        m_pTextControl = xr_new<CUILines>();
        m_pTextControl->SetOwner(this);
        m_pTextControl->SetTextAlignment(CGameFont::alLeft);
    }
    return m_pTextControl;
}

float CUIStatic::HeightOfText()
{
    // The lines are broken by the width of the last frame, and there was none yet.
    if (!fsimilar(TextItemControl()->m_wndSize.x, GetWidth()))
    {
        TextItemControl()->m_wndSize.x = GetWidth();
        TextItemControl()->ParseText(true);
    }
    return TextItemControl()->GetVisibleHeight();
}

void CUIStatic::AdjustHeightToText() { SetHeight(HeightOfText()); }

void CUIStatic::AdjustWidthToText()
{
    if (!m_pTextControl)
        return;
    float _len = m_pTextControl->GetFont()->SizeOf_(m_pTextControl->GetText());
    UI().ClientToScreenScaledWidth(_len);
    SetWidth(_len);
}

void CUIStatic::ColorAnimationSetTextureColor(u32 color, bool only_alpha)
{
    SetTextureColor((only_alpha) ? subst_alpha(GetTextureColor(), color) : color);
}

void CUIStatic::ColorAnimationSetTextColor(u32 color, bool only_alpha)
{
    SetTextColor((only_alpha) ? subst_alpha(GetTextColor(), color) : color);
}

void CUIStatic::FillDebugInfo()
{
    CUIWindow::FillDebugInfo();

    if (ImGui::CollapsingHeader(CUIStatic::GetDebugType()))
    {
        ImGui::Checkbox("Enable texture", &m_bTextureEnable);
        ImGui::Checkbox("Stretch texture", &m_bStretchTexture);
        ImGui::DragFloat2("Texture offset", (float*)&m_TextureOffset);
        //m_UIStaticItem->FillDebugInfo(); // XXX: to do
        ImGui::Checkbox("Enable heading", &m_bHeading);
        ImGui::Checkbox("Const heading", &m_bConstHeading);
        ImGui::DragFloat("Heading", &m_fHeading);
        //m_pTextControl->FillDebugInfo(); // XXX: to do
        ImGui::LabelText("Stat hint text", "%s", m_stat_hint_text.empty() ? "" : m_stat_hint_text.c_str());
    }
}

void CUIStatic::OnFocusLost()
{
    inherited::OnFocusLost();

    if (g_statHint->Owner() == this)
        g_statHint->Discard();
}

xr_string CUIStatic::Spoken() const
{
    const pcstr text = m_pTextControl ? m_pTextControl->GetText() : nullptr;
    if (text && *text)
        return text;
    // A button that is a picture is called by its hint.
    return m_stat_hint_text.size() ? StringTable().translate(m_stat_hint_text).c_str() : "";
}
