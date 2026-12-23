#include "pch.hpp"

#include "UICursor.h"
#include "ComboBox/UIComboBox.h"

#include "Static/UIStatic.h"
#include "Buttons/UIBtnHint.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/da_media.h"

void CUICursor::InitInternal()
{
    m_static = xr_new<CUIStatic>("ui_ani_cursor");
    m_static->InitTextureEx("ui" DELIMITER "ui_ani_cursor", "hud" DELIMITER "cursor");
    Frect rect;
    rect.set(0.0f, 0.0f, 40.0f, 40.0f);
    m_static->SetTextureRect(rect);
    Fvector2 sz;
    sz.set(rect.rb);
    sz.x *= UICore::get_current_kx();

    m_static->SetWndSize(sz);
    m_static->SetStretchTexture(true);

    OnDeviceReset();
}

void CUICursor::OnDeviceReset()
{
    correction.x = UI_BASE_WIDTH  / (float)Device.m_rcWindowClient.w;
    correction.y = UI_BASE_HEIGHT / (float)Device.m_rcWindowClient.h;

    SDL_Rect display;
    if (SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &display))
    {
        const u32 screen_size_x = display.w - display.x;
        const u32 screen_size_y = display.h - display.y;
        m_bound_to_system_cursor = screen_size_y >= Device.dwHeight && screen_size_x >= Device.dwWidth;
    }
    if (m_bound_to_system_cursor) // sanity
        Device.UpdateWindowRects();
}

void CUICursor::OnUIReset()
{
    xr_delete(m_static);
    InitInternal();
}

CUICursor::CUICursor()
{
    InitInternal();
    Device.overlays.Add(this, CRenderDevice::OverlayCursor);
}
//--------------------------------------------------------------------
CUICursor::~CUICursor()
{
    xr_delete(m_static);
    Device.overlays.Remove(this);
}

//--------------------------------------------------------------------
// 3D PDA: draw the cursor and hints into the currently bound PDA screen texture, and mark
// the frame so the regular fullscreen slot skips its own draw.
void CUICursor::RenderToPdaScreen()
{
    m_in_rt_pass = true;
    m_rt_frame = Device.dwFrame;
    OnRender();
    m_in_rt_pass = false;
}

u32 last_render_frame = 0;
void CUICursor::OnRender()
{
    if (!m_in_rt_pass && m_rt_frame == Device.dwFrame)
        return; // this frame's cursor+hints already live on the PDA screen texture

    // An open drop-down's list over every window; the hints of what lies under it wait while it is open.
    CUIComboBox::DrawOpenList();
    if (!CUIComboBox::AnyOpen())
    {
        g_btnHint->OnRender();
        g_statHint->OnRender();
    }

    if (!IsVisible())
        return;
#ifdef DEBUG
    VERIFY(last_render_frame != Device.dwFrame);
    last_render_frame = Device.dwFrame;

    if (bDebug)
    {
        CGameFont* F = UI().Font().pFontDI;
        F->SetAligment(CGameFont::alCenter);
        F->SetHeightI(0.02f);
        F->OutSetI(0.f, -0.9f);
        F->SetColor(0xffffffff);
        Fvector2 pt = GetCursorPosition();
        F->OutNext("%f-%f", pt.x, pt.y);
    }
#endif

    m_static->SetWndPos(vPos);
    m_static->Update();
    m_static->Draw();
}

namespace
{
// the cursor of the interface's own shaders (xms_ui_cursor), in screen pixels
void publish_cursor(const Fvector2& pos)
{
    g_da_ui_shader.cursor.set(pos.x / UI_BASE_WIDTH * float(Device.dwWidth), pos.y / UI_BASE_HEIGHT * float(Device.dwHeight));
}
} // namespace

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
    vPos = pos;
    publish_cursor(vPos);
    Ivector2 p;
    p.x = iFloor(vPos.x / correction.x);
    p.y = iFloor(vPos.y / correction.y);
    pInput->iSetMousePos(p);
}

void CUICursor::UpdateCursorPosition(Fvector2 pos)
{
    vPrevPos = vPos;
    if (pInput->IsExclusiveMode() || !m_bound_to_system_cursor)
    {
        // correction maps a mouse count onto the UI canvas through the window it was
        // measured in, so the sum below is exactly one desktop pixel per count whatever the
        // resolution, window mode or canvas size - the cursor matches the system pointer by
        // construction rather than by a tuned number. All that was missing was a way to ask
        // for anything else: the rate used to be a hard-coded 1.0 that no setting could reach.
        const float sens = psUICursorSens;
        vPos.x += pos.x * sens * correction.x;
        vPos.y += pos.y * sens * correction.y;
    }
    else
    {
        Ivector2 pti;
        pInput->iGetAsyncMousePos(pti);
        vPos.x = (float)pti.x * correction.x;
        vPos.y = (float)pti.y * correction.y;
    }
    clamp(vPos.x, 0.f, UI_BASE_WIDTH);
    clamp(vPos.y, 0.f, UI_BASE_HEIGHT);
    publish_cursor(vPos);
}

void CUICursor::WarpToWindow(const CUIWindow* wnd, bool center /*= false*/)
{
    if (!wnd)
    {
        SetUICursorPosition({ UI_BASE_WIDTH / 2.0f, UI_BASE_HEIGHT / 2.0f });
        return;
    }

    Fvector2 pos;
    wnd->GetAbsolutePos(pos);
    Fvector2 size = wnd->GetWndSize();
    if (center)
    {
        size.mul(0.5f);
        pos.add(size);
    }
    else
    {
        const Fvector2 sizeOfThird = Fvector2(size).div(3.0f);
        pos.add(size).sub(sizeOfThird);
    }
    SetUICursorPosition(pos);
}

Fvector2 CUICursor::GetCursorPosition() const
{
    return vPos;
}

Fvector2 CUICursor::GetCursorPositionDelta() const
{
    return
    {
        vPos.x - vPrevPos.x,
        vPos.y - vPrevPos.y
    };
}
