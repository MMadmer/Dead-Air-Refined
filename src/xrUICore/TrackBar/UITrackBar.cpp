#include "pch.hpp"
#include "UITrackBar.h"
#include "Buttons/UI3tButton.h"
#include "Cursor/UICursor.h"
#include "XML/UITextureMaster.h"
#include "Static/UIShape.h"
#include "xrEngine/xr_input.h"

constexpr pcstr UI_SLIDER_BAR = "ui_inGame2_opt_slider_bar";

constexpr pcstr UI_SLIDER_ENABLED = "ui_slider_e";
constexpr pcstr UI_SLIDER_DISABLED = "ui_slider_d";

constexpr pcstr SLIDER_BOX_TEXTURE = "ui_inGame2_opt_slider_box";
constexpr pcstr SLIDER_BOX_TEXTURE_E = "ui_inGame2_opt_slider_box_e";

constexpr pcstr SLIDER_BUTTON_TEXTURE = "ui_slider_button";
constexpr pcstr SLIDER_BUTTON_TEXTURE_E = "ui_slider_button_e";

CUITrackBar::CUITrackBar()
    : m_b_invert(false), m_b_is_float(true), m_b_bound_already_set(false),
      m_f{.val = 0.f, .max = 1.f, .min = 0.f, .step = 0.01f, .opt_backup_value = 0.f}
{
    m_pSlider = xr_new<CUI3tButton>();
    AttachChild(m_pSlider);
    m_pSlider->SetAutoDelete(true);

    m_static = xr_new<CUIStatic>("Value as text");
    m_static->Enable(false);
    AttachChild(m_static);
    m_static->SetAutoDelete(true);

    m_b_mouse_capturer = false;

    // We already have input logic for the track bar
    // Separately existing slider will slightly pollute
    // the focus search
    UI().Focus().UnregisterFocusable(m_pSlider);

    UI().Focus().RegisterFocusable(this);
}

CUITrackBar::~CUITrackBar()
{
    UI().Focus().UnregisterFocusable(this);
}

bool CUITrackBar::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    CUIWindow::OnMouseAction(x, y, mouse_action);

    switch (mouse_action)
    {
    case WINDOW_MOUSE_MOVE:
    {
        if (m_bCursorOverWindow && m_b_mouse_capturer)
        {
            if (pInput->iGetAsyncKeyState(MOUSE_1))
                UpdatePosRelativeToMouse();
        }
        return true;
    }
    case WINDOW_LBUTTON_DOWN:
    {
        m_b_mouse_capturer = m_bCursorOverWindow;
        StayAwake(m_b_mouse_capturer);
        if (m_b_mouse_capturer)
            UpdatePosRelativeToMouse();

        return true;
    }
    case WINDOW_LBUTTON_UP:
    {
        m_b_mouse_capturer = false;
        return true;
    }
    case WINDOW_MOUSE_WHEEL_UP:
    {
        StepLeft();
        return true;
    }
    case WINDOW_MOUSE_WHEEL_DOWN:
    {
        StepRight();
        return true;
    }
    default: break;
    } // switch (mouse_action)

    return false;
}

bool CUITrackBar::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    CUIWindow::OnKeyboardAction(dik, keyboard_action);

    if (CursorOverWindow() && keyboard_action == WINDOW_KEY_PRESSED)
    {
        switch (GetBindedAction(dik, EKeyContext::UI))
        {
        case kUI_MOVE_LEFT:
            StepLeft();
            UI().GetUICursor().WarpToWindow(m_pSlider);
            return true;
        case kUI_MOVE_RIGHT:
            StepRight();
            UI().GetUICursor().WarpToWindow(m_pSlider);
            return true;
        default: break;
        }
    }

    return false;
}

bool CUITrackBar::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    CUIWindow::OnControllerAction(axis, state, controller_action);

    if (controller_action == WINDOW_KEY_PRESSED && CursorOverWindow() && IsBinded(kUI_MOVE, axis, EKeyContext::UI))
    {
        if (std::abs(state.x) > 0.5f && std::abs(state.y) < 0.2f)
        {
            if (state.x < 0)
            {
                StepLeft();
                UI().GetUICursor().WarpToWindow(m_pSlider);
                return true;
            }
            else
            {
                StepRight();
                UI().GetUICursor().WarpToWindow(m_pSlider);
                return true;
            }
        }
    }

    return false;
}

void CUITrackBar::InitTrackBar(Fvector2 pos, Fvector2 size)
{
    InitIB(pos, size);

    // Try to init enabled state with UI_SLIDER_BAR texture
    // If it was successful then init disabled state too
    if (InitState(S_Enabled, UI_SLIDER_BAR, false))
    {
        InitState(S_Disabled, UI_SLIDER_BAR);
    }
    else // Try to initialize with SOC/CS texture names
    {
        InitState(S_Enabled, UI_SLIDER_ENABLED, false);
        InitState(S_Disabled, UI_SLIDER_DISABLED, false);
    }

    float item_width = 0.f;
    float item_height = 0.f;

    // Try to get width, if successful then get height too
    if (CUITextureMaster::GetTextureWidth(SLIDER_BOX_TEXTURE_E, item_width))
    {
        CUITextureMaster::GetTextureHeight(SLIDER_BOX_TEXTURE_E, item_height);
    }
    else // Try to get width and height with SOC/CS texture names
    {
        CUITextureMaster::GetTextureWidth(SLIDER_BUTTON_TEXTURE_E, item_width);
        CUITextureMaster::GetTextureHeight(SLIDER_BUTTON_TEXTURE_E, item_height);
    }

    item_width *= UI().get_current_kx();
    m_pSlider->InitButton({ 0.f, 0.f }, { item_width, item_height });

    if (!m_pSlider->InitTexture(SLIDER_BOX_TEXTURE, false))
       m_pSlider->InitTexture(SLIDER_BUTTON_TEXTURE, false);

    // A runner drawn by the shader is as high as the scale and half as wide; a picture has a size of its own.
    if (m_pSlider->GetShapeSkin())
    {
        m_pSlider->SetWidth(size.y * 0.5f * UI().get_current_kx());
        m_pSlider->SetHeight(size.y);
    }

    SetCurrentState(S_Enabled);
}

void CUITrackBar::Draw()
{
    // The ticks of the scale are lit up to the runner, from the end the value grows from.
    const SUIShapeSkin* skin = GetShapeSkin();
    if (!skin && m_states[S_Enabled])
        skin = m_states[S_Enabled]->GetShapeSkin();
    if (skin)
    {
        SUIShapeStyle look = skin->looks[!m_bIsEnabled ? SUIShapeSkin::Disabled :
            m_bCursorOverWindow ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal];
        look.from = GetInvert() ? m_lit : 0.f;
        look.fraction = GetInvert() ? 1.f : m_lit;
        Frect rect;
        GetAbsoluteRect(rect);
        UIShape::Draw(rect, look);
    }
    else
        CUI_IB_FrameLineWnd::Draw();
    m_pSlider->Paint();
    m_static->Paint();
}

void CUITrackBar::Update()
{
    CUIWindow::Update();

    if (m_b_mouse_capturer && !pInput->iGetAsyncKeyState(MOUSE_1))
        m_b_mouse_capturer = false;
    if (!m_b_mouse_capturer)
        StayAwake(false);
}

void CUITrackBar::SetCurrentOptValue()
{
    if (m_b_is_float)
    {
        float fake_min, fake_max;
        if (!m_b_bound_already_set)
            GetOptFloatValue(m_f.val, m_f.min, m_f.max);
        else
            GetOptFloatValue(m_f.val, fake_min, fake_max);
    }
    else
    {
        int fake_min, fake_max;
        if (!m_b_bound_already_set)
            GetOptIntegerValue(m_i.val, m_i.min, m_i.max);
        else
            GetOptIntegerValue(m_i.val, fake_min, fake_max);
    }

    UpdatePos();
}

void CUITrackBar::SaveOptValue()
{
    CUIOptionsItem::SaveOptValue();
    if (m_b_is_float)
        SaveOptFloatValue(m_f.val);
    else
        SaveOptIntegerValue(m_i.val);
}

bool CUITrackBar::IsChangedOptValue() const
{
    if (m_b_is_float)
    {
        return !fsimilar(m_f.opt_backup_value, m_f.val);
    }
    else
    {
        return (m_i.opt_backup_value != m_i.val);
    }
}

void CUITrackBar::SaveBackUpOptValue()
{
    if (m_b_is_float)
        m_f.opt_backup_value = m_f.val;
    else
        m_i.opt_backup_value = m_i.val;
}

void CUITrackBar::UndoOptValue()
{
    if (m_b_is_float)
        m_f.val = m_f.opt_backup_value;
    else
        m_i.val = m_i.opt_backup_value;

    UpdatePos();
    CUIOptionsItem::UndoOptValue();
}

void CUITrackBar::SetStep(float step)
{
    if (m_b_is_float)
        m_f.step = step;
    else
        m_i.step = iFloor(step);
}

void CUITrackBar::Enable(bool status)
{
    m_bIsEnabled = status;
    SetCurrentState(m_bIsEnabled ? S_Enabled : S_Disabled);
    m_pSlider->Enable(m_bIsEnabled);
}

void CUITrackBar::StepLeft()
{
    if (m_b_is_float)
    {
        m_f.val -= GetInvert() ? -m_f.step : m_f.step;
        clamp(m_f.val, m_f.min, m_f.max);
    }
    else
    {
        m_i.val -= GetInvert() ? -m_i.step : m_i.step;
        clamp(m_i.val, m_i.min, m_i.max);
    }
    GetMessageTarget()->SendMessage(this, BUTTON_CLICKED, nullptr);
    UpdatePos();
    OnChangedOptValue();
}

void CUITrackBar::SetValue(float value)
{
    if (m_b_is_float)
    {
        m_f.val = value;
        clamp(m_f.val, m_f.min, m_f.max);
    }
    else
    {
        m_i.val = iFloor(value + 0.5f);
        clamp(m_i.val, m_i.min, m_i.max);
    }
    UpdatePos();
    OnChangedOptValue();
}

void CUITrackBar::StepRight()
{
    if (m_b_is_float)
    {
        m_f.val += GetInvert() ? -m_f.step : m_f.step;
        clamp(m_f.val, m_f.min, m_f.max);
    }
    else
    {
        m_i.val += GetInvert() ? -m_i.step : m_i.step;
        clamp(m_i.val, m_i.min, m_i.max);
    }
    GetMessageTarget()->SendMessage(this, BUTTON_CLICKED, nullptr);
    UpdatePos();
    OnChangedOptValue();
}

void CUITrackBar::UpdatePosRelativeToMouse()
{
    float _bkf = 0.0f;
    int _bki = 0;
    if (m_b_is_float)
    {
        _bkf = m_f.val;
    }
    else
    {
        _bki = m_i.val;
    }

    float btn_width = m_pSlider->GetWidth();
    float window_width = GetWidth();
    float fpos = cursor_pos.x;

    if (GetInvert())
        fpos = window_width - fpos;

    if (fpos < btn_width / 2)
        fpos = btn_width / 2;
    else if (fpos > window_width - btn_width / 2)
        fpos = window_width - btn_width / 2;

    const float fmax = (m_b_is_float) ? m_f.max : (float)m_i.max;
    const float fmin = (m_b_is_float) ? m_f.min : (float)m_i.min;
    const float fstep = (m_b_is_float) ? m_f.step : (float)m_i.step;

    float fval = (fmax - fmin) * (fpos - btn_width / 2) / (window_width - btn_width) + fmin;

    const float d = (fval - fmin);

    const float val = d / fstep;
    const int vi = iFloor(val);
    float vf = fstep * vi;

    if (d - vf > fstep / 2.0f)
        vf += fstep;

    fval = fmin + vf;

    clamp(fval, fmin, fmax);

    if (m_b_is_float)
        m_f.val = fval;
    else
        m_i.val = iFloor(fval);

    bool b_ch = false;
    if (m_b_is_float)
    {
        b_ch = !fsimilar(_bkf, m_f.val);
    }
    else
    {
        b_ch = (_bki != m_i.val);
    }

    if (b_ch)
        GetMessageTarget()->SendMessage(this, BUTTON_CLICKED, nullptr);

    UpdatePos();
    OnChangedOptValue();
}

void CUITrackBar::UpdatePos()
{
    float btn_width = m_pSlider->GetWidth();
    float window_width = GetWidth();
    float free_space = window_width - btn_width;
    Fvector2 pos = m_pSlider->GetWndPos();

    const float fval = (m_b_is_float) ? m_f.val : (float)m_i.val;
    const float fmax = (m_b_is_float) ? m_f.max : (float)m_i.max;
    const float fmin = (m_b_is_float) ? m_f.min : (float)m_i.min;

    const float share = fmax > fmin ? (fval - fmin) / (fmax - fmin) : 0.f;
    pos.x = share * free_space;
    if (GetInvert())
        pos.x = free_space - pos.x;

    m_pSlider->SetWndPos(pos);
    Change(m_lit, (pos.x + btn_width * 0.5f) / _max(window_width, 1.f));

    if (m_static->IsEnabled())
    {
        string256 buff;
        if (m_b_is_float)
        {
            xr_sprintf(buff, (m_static_format.empty() ? "%.1f" : m_static_format.c_str()), m_f.val);
        }
        else
        {
            xr_sprintf(buff, (m_static_format.empty() ? "%d" : m_static_format.c_str()), m_i.val);
        }
        m_static->TextItemControl()->SetTextST(buff);
    }
}

void CUITrackBar::SetDefaultOptValue()
{
    const pcstr value = GetOptDefault();
    if (!value)
        return;

    if (m_b_is_float)
        m_f.val = clampr(static_cast<float>(atof(value)), m_f.min, m_f.max);
    else
        m_i.val = clampr(atoi(value), m_i.min, m_i.max);

    UpdatePos();
    OnChangedOptValue();
}

bool CUITrackBar::GetCheck()
{
    VERIFY(!m_b_is_float);
    return !!m_i.val;
}

void CUITrackBar::SetCheck(bool b)
{
    VERIFY(!m_b_is_float);
    m_i.val = (b) ? m_i.max : m_i.min;
}

void CUITrackBar::SetOptIBounds(int imin, int imax)
{
    m_i.min = imin;
    m_i.max = imax;
    if (m_i.val < m_i.min || m_i.val > m_i.max)
    {
        clamp(m_i.val, m_i.min, m_i.max);
        OnChangedOptValue();
    }
}

void CUITrackBar::SetOptFBounds(float fmin, float fmax)
{
    m_f.min = fmin;
    m_f.max = fmax;
    if (m_f.val < m_f.min || m_f.val > m_f.max)
    {
        clamp(m_f.val, m_f.min, m_f.max);
        OnChangedOptValue();
    }
}
