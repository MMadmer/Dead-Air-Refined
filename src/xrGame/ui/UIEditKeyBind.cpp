#include "StdAfx.h"

#include "UIEditKeyBind.h"
#include "xrEngine/xr_level_controller.h"
#include "Common/object_broker.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/XML/UITextureMaster.h"

CUIEditKeyBind::CUIEditKeyBind(bool primary, bool isGamepadBinds /*= false*/)
    : CUIStatic("CUIEditKeyBind")
{
    m_primary = primary;
    m_isGamepadBinds = isGamepadBinds;
    m_isEditMode = false;
    TextItemControl()->SetTextComplexMode(false);
    m_keyboard = nullptr;
    m_opt_backup_value = nullptr;
    m_action = nullptr;
    UI().Focus().RegisterFocusable(this);
    pInput->RegisterKeyMapChangeWatcher(this, REG_PRIORITY_NORMAL);
}

CUIEditKeyBind::~CUIEditKeyBind()
{
    pInput->RemoveKeyMapChangeWatcher(this);
    UI().Focus().UnregisterFocusable(this);
}

u32 CutStringByLength(CGameFont* font, LPCSTR src, pstr dst, u32 dst_size, float length)
{
    if (font->IsMultibyte())
    {
        u16 nPos = font->GetCutLengthPos(length, src);
        VERIFY(nPos < dst_size);
        strncpy_s(dst, dst_size, src, nPos);
        dst[nPos] = '\0';
        return nPos;
    }
    else
    {
        float text_len = font->SizeOf_(src);
        UI().ClientToScreenScaledWidth(text_len);
        VERIFY(xr_strlen(src) <= dst_size);
        xr_strcpy(dst, dst_size, src);

        while (text_len > length)
        {
            dst[xr_strlen(dst) - 1] = 0;
            VERIFY(xr_strlen(dst));
            text_len = font->SizeOf_(dst);
            UI().ClientToScreenScaledWidth(text_len);
        }

        return xr_strlen(dst);
    }
}

void CUIEditKeyBind::SetText(const char* text)
{
    if (!text || 0 == xr_strlen(text))
        TextItemControl()->SetText("---");
    else
    {
        string256 buff;

        CutStringByLength(TextItemControl()->GetFont(), text, buff, sizeof(buff), GetWidth());

        TextItemControl()->SetText(buff);
    }
}

void CUIEditKeyBind::InitKeyBind(Fvector2 pos, Fvector2 size)
{
    CUIStatic::SetWndPos(pos);
    CUIStatic::SetWndSize(size);

    if (CUITextureMaster::ItemExist("ui_listline2")) // cop
        InitTexture("ui_listline2");
    else if (CUITextureMaster::ItemExist("ui_options_string")) // soc
        InitTexture("ui_options_string");
    else if (CUITextureMaster::ItemExist("ui_options_string_back")) // cs (exists in soc also, that's why it's last)
        InitTexture("ui_options_string_back");

    TextItemControl()->SetFont(UI().Font().pFontLetterica16Russian);
    SetStretchTexture(true);
    SetEditMode(false);
}

void CUIEditKeyBind::OnFocusLost()
{
    CUIStatic::OnFocusLost();
    SetEditMode(false);
    TextItemControl()->SetTextColor((subst_alpha(TextItemControl()->GetTextColor(), color_get_A(0xffffffff))));
}

bool CUIEditKeyBind::OnMouseDown(int mouse_btn)
{
    if (m_isEditMode)
    {
        string64 message;

        m_keyboard = DikToPtr(mouse_btn, true);
        if (!m_keyboard)
            return true;

        SetValue();
        OnFocusLost();

        xr_strcpy(message, m_action->action_name);
        xr_strcat(message, "=");
        xr_strcat(message, m_keyboard->key_name);
        SendMessage2Group("key_binding", message);

        return true;
    }

    if (mouse_btn == MOUSE_1)
        SetEditMode(m_bCursorOverWindow);

    return CUIStatic::OnMouseDown(mouse_btn);
}

bool CUIEditKeyBind::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
        return false;

    if (CUIStatic::OnKeyboardAction(dik, keyboard_action))
        return true;

    string64 message;
    if (m_isEditMode)
    {
        const bool is_gamepad_key = dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX;

        // strictly separate keyboard/mouse from gamepad bindings
        if (m_isGamepadBinds != is_gamepad_key)
            return true;
        // these two are a stick's
        if (m_isGamepadBinds && (m_action->id == kMOVE_AROUND || m_action->id == kLOOK_AROUND))
            return true;

        m_keyboard = DikToPtr(dik, true);
        if (!m_keyboard)
            return true;

        SetValue();

        xr_strcpy(message, m_action->action_name);
        xr_strcat(message, "=");
        xr_strcat(message, m_keyboard->key_name);
        OnFocusLost();
        SendMessage2Group("key_binding", message);
        return true;
    }
    return false;
}

bool CUIEditKeyBind::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (CUIStatic::OnControllerAction(axis, state, controller_action))
        return true;

    if (m_isEditMode)
    {
        // strictly separate keyboard/mouse from gamepad bindings
        // The trigger that opened the cell is let go of after that, and a stick is for the two actions it can do.
        const bool stick = axis == XR_CONTROLLER_AXIS_LEFT || axis == XR_CONTROLLER_AXIS_RIGHT;
        if (!m_isGamepadBinds || controller_action != WINDOW_KEY_PRESSED ||
            stick != (m_action->id == kMOVE_AROUND || m_action->id == kLOOK_AROUND))
            return true;

        m_keyboard = DikToPtr(axis, true);
        if (!m_keyboard)
            return true;

        SetValue();

        string64 message;
        xr_strcpy(message, m_action->action_name);
        xr_strcat(message, "=");
        xr_strcat(message, m_keyboard->key_name);
        OnFocusLost();
        SendMessage2Group("key_binding", message);
        return true;
    }

    return false;
}

void CUIEditKeyBind::Draw()
{
    CUIStatic::Draw();
    if (!m_isGamepadBinds || !m_keyboard)
        return;
    const float alpha = m_isEditMode ? 0.55f + 0.45f * _sin(Device.ContinualSeconds() * 6.f) : 1.f;
    UIPadGlyph::Draw(m_keyboard->dik, GetAbsoluteCenterPos(), GetHeight() * 1.05f, alpha);
}

void CUIEditKeyBind::SetEditMode(bool b)
{
    m_isEditMode = b;

    if (b)
    {
        SetColorAnimation("ui_map_area_anim", LA_CYCLIC | LA_ONLYALPHA | LA_TEXTCOLOR);
        TextureOn();
        if (GetParent())
            GetParent()->SetKeyboardCapture(this, true);
    }
    else
    {
        SetColorAnimation(nullptr, 0);
        TextureOff();
        if (GetParent())
            GetParent()->SetKeyboardCapture(this, false);
    }
}

void CUIEditKeyBind::AssignProps(const shared_str& entry, const shared_str& group)
{
    CUIOptionsItem::AssignProps(entry, group);
    m_action = ActionNameToPtr(entry.c_str());
}

void CUIEditKeyBind::SetValue()
{
    if (m_keyboard && m_isGamepadBinds)
        TextItemControl()->SetText("");
    else
        SetText(m_keyboard ? m_keyboard->key_local_name.c_str() : nullptr);
}

void CUIEditKeyBind::SetCurrentOptValue()
{
    VERIFY(m_action);
    if (!m_action)
        return;
    key_binding* binding = &g_key_bindings[m_action->id];

    int idx = (!m_isGamepadBinds) ? ((m_primary) ? 0 : 1) : 2;
    m_keyboard = binding->m_keyboard[idx];

    SetValue();
}

void CUIEditKeyBind::SaveOptValue()
{
    CUIOptionsItem::SaveOptValue();
    BindAction2Key();
}

void CUIEditKeyBind::SaveBackUpOptValue()
{
    CUIOptionsItem::SaveBackUpOptValue();
    m_opt_backup_value = m_keyboard;
}

void CUIEditKeyBind::UndoOptValue()
{
    m_keyboard = m_opt_backup_value;
    CUIOptionsItem::UndoOptValue();
}

bool CUIEditKeyBind::IsChangedOptValue() const
{
    return m_keyboard != m_opt_backup_value;
}

void CUIEditKeyBind::BindAction2Key()
{
    if (m_keyboard)
    {
        xr_string comm_bind = (!m_isGamepadBinds) ? ((m_primary) ? "bind " : "bind_sec ") : "bind_gpad ";
        comm_bind += m_action->action_name;
        comm_bind += " ";
        comm_bind += m_keyboard->key_name;
        Console->Execute(comm_bind.c_str());
    }
}

void CUIEditKeyBind::OnMessage(LPCSTR message)
{
    // message = "command=key"
    int eq = (int)strcspn(message, "=");

    if (!m_keyboard)
        return;

    if (0 != xr_strcmp(m_keyboard->key_name, message + eq + 1))
        return;

    string64 command;
    xr_strcpy(command, message);
    command[eq] = 0;

    if (0 == xr_strcmp(m_action->action_name, command))
        return; // fuck

    game_action* other_action = ActionNameToPtr(command);

    // the same rule as the bind command's
    if (CanShareKey(*m_action, *other_action))
        return;

    SetText("---");
    m_keyboard = nullptr;
}
