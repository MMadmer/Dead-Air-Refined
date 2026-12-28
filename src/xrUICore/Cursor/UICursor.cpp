#include "pch.hpp"

#include "UICursor.h"
#include "ui_focus.h"
#include "ComboBox/UIComboBox.h"

#include "Static/UIStatic.h"
#include "Buttons/UIBtnHint.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/da_media.h"
#include "xrCore/XMS/xms_core.h"

void CUICursor::InitInternal()
{
    m_static = xr_new<CUIStatic>("ui_ani_cursor");
    m_shown = XMS::ShownCursor();
    Fvector2 sz;
    if (m_shown)
    {
        const XMS::ScreenLayer& picture = m_shown->picture;
        const float height = m_shown->size * 0.01f * UI_BASE_HEIGHT;
        sz.set(height, height);
        if (picture.kind == XMS::ScreenLayer::Shader)
            m_static->InitTextureEx(picture.base.empty() ? "ui" DELIMITER "ui_common" : picture.base.c_str(), picture.name.c_str());
        else
        {
            m_static->InitTextureEx(picture.name.c_str(), "hud" DELIMITER "default");
            u32 w = 0, h = 0;
            if (da_media_size(picture.name.c_str(), w, h) && w && h)
                sz.x *= float(w) / float(h);
        }
        m_point.set(m_shown->point_x * 0.01f * sz.x * UICore::get_current_kx(), m_shown->point_y * 0.01f * sz.y);
    }
    else
    {
        m_static->InitTextureEx("ui" DELIMITER "ui_ani_cursor", "hud" DELIMITER "cursor");
        Frect rect;
        rect.set(0.0f, 0.0f, 40.0f, 40.0f);
        m_static->SetTextureRect(rect);
        sz.set(rect.rb);
        m_point = {};
    }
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

    // Who steps from button to button sees the frame of the one he stands on.
    if (!IsVisible() || UI().Focus().Stepping())
        return;

    m_static->SetWndPos(Fvector2().sub(vPos, m_point));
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

void CUICursor::SetVisible(bool visible)
{
    // (Another game mode may bring another module's cursor.)
    if (visible && !bVisible && XMS::ShownCursor() != m_shown)
        OnUIReset();
    bVisible = visible;
    pInput->MovesCursor(visible);
}

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
    vPos = UI().Space().Out(pos);
    publish_cursor(vPos);
    Ivector2 p;
    p.x = iFloor(vPos.x / correction.x);
    p.y = iFloor(vPos.y / correction.y);
    if (pInput)
        pInput->iSetMousePos(p);
}

void CUICursor::UpdateCursorPosition(Fvector2 pos)
{
    vPrevPos = vPos;
    if (pInput->IsExclusiveMode() || !m_bound_to_system_cursor)
    {
        // The input gives desktop pixels at the speed of the system's pointer; the correction turns them into units of
        // the canvas, so the cursor keeps pace with the pointer in any resolution and window mode.
        vPos.x += pos.x * psUICursorSens * correction.x;
        vPos.y += pos.y * psUICursorSens * correction.y;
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
        SetUICursorPosition(UI().Space().In({ UI_BASE_WIDTH / 2.0f, UI_BASE_HEIGHT / 2.0f }));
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
    return UI().Space().In(vPos);
}

Fvector2 CUICursor::GetCursorPositionDelta() const
{
    return Fvector2().sub(vPos, vPrevPos).div(UI().Space().scale);
}
