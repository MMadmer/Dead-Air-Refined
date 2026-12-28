#include "pch.hpp"
#include "UIButton.h"
#include "UIBtnHint.h"
#include "Cursor/UICursor.h"
#include "xrEngine/xr_input.h"
#include "Windows/UIWindow.h"
#include "Static/UIPadGlyph.h"
#include "Static/UIShapeStyle.h"

#define PUSH_OFFSET_RIGHT 1
#define PUSH_OFFSET_DOWN 1

CUIButton::CUIButton() : CUIStatic("CUIButton")
{
    m_eButtonState = BUTTON_NORMAL;
    m_bIsSwitch = false;

    for (auto& accelerator : m_accelerators)
    {
        accelerator.accel = -1;
    }

    TextItemControl()->SetTextComplexMode(false);
    TextItemControl()->SetTextAlignment(CGameFont::alCenter); // this will create class instance for m_pLines
    TextItemControl()->SetVTextAlignment(valCenter);

    UI().Focus().RegisterFocusable(this);
}

CUIButton::~CUIButton()
{
    UI().Focus().UnregisterFocusable(this);
}

void CUIButton::Reset()
{
    ForgetCursor();
    inherited::Reset();
}

void CUIButton::Enable(bool status)
{
    CUIStatic::Enable(status);

    if (!status && m_bCursorOverWindow)
        ForgetCursor();
}

bool CUIButton::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;

    switch (m_eButtonState)
    {
    case BUTTON_NORMAL:
    {
        if (mouse_action == WINDOW_LBUTTON_DOWN || mouse_action == WINDOW_LBUTTON_DB_CLICK)
        {
            SetButtonState(BUTTON_PUSHED);
            GetMessageTarget()->SendMessage(this, BUTTON_DOWN, nullptr);
            return true;
        }
    }
    break;
    case BUTTON_PUSHED:
    {
        if (mouse_action == WINDOW_LBUTTON_UP)
        {
            if (m_bCursorOverWindow)
                OnClick();

            if (!m_bIsSwitch)
                SetButtonState(BUTTON_NORMAL);
        }
        else if (mouse_action == WINDOW_MOUSE_MOVE)
        {
            if (!m_bCursorOverWindow && !m_bIsSwitch)
                SetButtonState(BUTTON_UP);
        }
    }
    break;
    case BUTTON_UP:
    {
        if (mouse_action == WINDOW_MOUSE_MOVE)
        {
            if (m_bCursorOverWindow)
                SetButtonState(BUTTON_PUSHED);
        }
        else if (mouse_action == WINDOW_LBUTTON_UP)
        {
            SetButtonState(BUTTON_NORMAL);
        }
    }
    break;
    };
    return false;
}

void CUIButton::OnClick() { GetMessageTarget()->SendMessage(this, BUTTON_CLICKED); }
u8 CUIButton::ShapeLook() const
{
    if (!m_bIsEnabled)
        return SUIShapeSkin::Disabled;
    if (m_eButtonState == BUTTON_PUSHED)
        return m_bIsSwitch ? SUIShapeSkin::Checked : SUIShapeSkin::Pushed;
    // under the cursor, the way a textured button lights up (pad navigation moves the cursor)
    if (m_bCursorOverWindow)
        return SUIShapeSkin::Highlight;
    return SUIShapeSkin::Normal;
}

void CUIButton::ApplySkinTextColor(bool restore)
{
    const SUIShapeSkin* skin = GetShapeSkin();
    if (!skin)
        return;
    if (!m_skinTextBaseSet)
    {
        m_skinTextBase = TextItemControl()->GetTextColor();
        m_skinTextBaseSet = true;
    }
    const auto look = SUIShapeSkin::Look(ShapeLook());
    // a state without a caption colour of its own carries normal's (UIShape::ReadSkinNode)
    if (skin->HasText(look) || skin->HasText(SUIShapeSkin::Normal))
        TextItemControl()->SetTextColor(skin->text[look]);
    else if (restore)
        TextItemControl()->SetTextColor(m_skinTextBase);
}

void CUIButton::Draw()
{
    Restate();
    inherited::Draw();
    // The sign stands by the caption; on a large key, in its corner; on a small one there is no room for it.
    const bool key = GetWidth() < GetHeight() * 2.5f;
    if (!UIPadGlyph::InUse() || !m_bIsEnabled || (key && GetHeight() < 60.f))
        return;

    const auto draw = [&](int dik)
    {
        const float size = key ? 20.f : std::clamp(GetHeight() * 0.72f, 14.f, 26.f);
        Frect rect;
        GetAbsoluteRect(rect);
        float across = rect.rb.x - size * (key ? 1.1f : 0.8f) * UI().get_current_kx();
        // before the words of a centred caption while there is room, else at the end
        if (CUILines* const words = TextItemControl(); !key && words->GetTextAlignment() == CGameFont::alCenter)
        {
            const float before = (rect.lt.x + rect.rb.x - words->GetVisibleWidth()) * 0.5f - size * UI().get_current_kx();
            if (before - size * 0.6f * UI().get_current_kx() > rect.lt.x)
                across = before;
        }
        return UIPadGlyph::Draw(dik, { across, key ? rect.rb.y - size * 1.1f : (rect.lt.y + rect.rb.y) * 0.5f }, size);
    };
    if (m_pad_sign)
    {
        if (*m_pad_sign != kNOTBINDED)
            draw(GetActionDik(*m_pad_sign, 2));
        return;
    }
    for (const auto [accelerator, isKey] : m_accelerators)
    {
        if (accelerator != -1 && (!isKey || accelerator > XR_CONTROLLER_BUTTON_INVALID) &&
            draw(isKey ? accelerator : GetActionDik(EGameActions(accelerator), 2)))
            break;
    }
}

void CUIButton::DrawTexture()
{
    if (!m_bTextureEnable)
        SkipShapeSkin();
    else if (DrawShapeSkin())
        return;

    Frect rect;
    GetAbsoluteRect(rect);

    if (m_bTextureEnable && GetShader() && GetShader()->inited())
    {
        if (GetButtonState() == BUTTON_UP || GetButtonState() == BUTTON_NORMAL)
            m_UIStaticItem.SetPos(rect.lt.x + m_TextureOffset.x, rect.lt.y + m_TextureOffset.y);
        else
            m_UIStaticItem.SetPos(
                rect.lt.x + PUSH_OFFSET_RIGHT + m_TextureOffset.x, rect.lt.y + PUSH_OFFSET_DOWN + m_TextureOffset.y);

        if (m_bStretchTexture)
            m_UIStaticItem.SetSize(Fvector2().set(rect.width(), rect.height()));
        else
            m_UIStaticItem.SetSize(
                Fvector2().set(m_UIStaticItem.GetTextureRect().width(), m_UIStaticItem.GetTextureRect().height()));

        if (Heading())
            m_UIStaticItem.Render(GetHeading());
        else
            m_UIStaticItem.Render();
    }
}

void CUIButton::DrawText()
{
    // XXX: use `right_offset` and `down_offset` variables
    [[maybe_unused]] float right_offset;
    [[maybe_unused]] float down_offset;

    if (GetButtonState() == BUTTON_UP || GetButtonState() == BUTTON_NORMAL)
    {
        right_offset = 0;
        down_offset = 0;
    }
    else
    {
        right_offset = PUSH_OFFSET_RIGHT;
        down_offset = PUSH_OFFSET_DOWN;
    }

    CUIStatic::DrawText();
}

bool is_in2(const Frect& b1, const Frect& b2)
{
    return (b1.lt.x < b2.lt.x) && (b1.rb.x > b2.rb.x) && (b1.lt.y < b2.lt.y) && (b1.rb.y > b2.rb.y);
}

void CUIButton::Update()
{
    inherited::Update();

    if (CursorOverWindow() && m_hint_text.size() && g_btnHint->Vacant() &&
        Device.dwTimeContinual > m_dwFocusReceiveTime + 700)
        g_btnHint->ShowFor(this, m_hint_text.c_str());
    if (g_btnHint->Owner() == this)
        g_btnHint->Draw_();
}

void CUIButton::OnFocusLost()
{
    inherited::OnFocusLost();

    if (m_eButtonState == BUTTON_PUSHED && pInput->iGetAsyncKeyState(MOUSE_1) && !m_bIsSwitch)
        SetButtonState(BUTTON_NORMAL); //???

    if (g_btnHint->Owner() == this)
        g_btnHint->Discard();
}

bool CUIButton::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (WINDOW_KEY_PRESSED == keyboard_action)
    {
        if (IsAccelerator(dik))
        {
            OnClick();
            return true;
        }
    }
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

void CUIButton::SetAccelerator(int iAccel, bool isKey, size_t idx)
{
    R_ASSERT1_CURE(idx < std::size(m_accelerators), return);
    m_accelerators[idx] = { (s16)iAccel, isKey };
}

bool CUIButton::IsAccelerator(int iAccel) const
{
    for (const auto [accelerator, isKey] : m_accelerators)
    {
        if (accelerator == -1)
            continue;
        if (isKey)
        {
            if (accelerator == iAccel)
                return true;
        }
        else
        {
            if (IsBinded(static_cast<EGameActions>(accelerator), iAccel))
                return true;
            if (IsBinded(static_cast<EGameActions>(accelerator), iAccel, EKeyContext::UI))
                return true;
        }
    }
    return false;
}

xr_string CUIButton::Spoken() const
{
    const xr_string words = CUIStatic::Spoken();
    return words.empty() && m_hint_text.size() ? xr_string(StringTable().translate(m_hint_text).c_str()) : words;
}
