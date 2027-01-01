#include "pch.hpp"

#include "xrInterface/Views/Menu/UIEditKeyBind.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
// configs\engine\key_page.ltx
struct KeyField
{
    shared_str font;
    float font_size;
    xr_vector<shared_str> backs;
    float cross, cross_line, sign;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(font_size, "font_size");
        in(backs, "backs");
        in(cross, "cross");
        in(cross_line, "cross_line");
        in(sign, "sign");
    }
};
const Tuning::Table<KeyField> g_key_field{"engine_key_page_field"};
} // namespace

CUIEditKeyBind::CUIEditKeyBind(bool primary, bool isGamepadBinds /*= false*/)
    : CUIStatic("CUIEditKeyBind"), m_primary(primary), m_isGamepadBinds(isGamepadBinds)
{
    TextItemControl()->SetTextComplexMode(false);
    UI().Focus().RegisterFocusable(this);
    pInput->RegisterKeyMapChangeWatcher(this);
}

CUIEditKeyBind::~CUIEditKeyBind()
{
    pInput->RemoveKeyMapChangeWatcher(this);
    UI().Focus().UnregisterFocusable(this);
}

void CUIEditKeyBind::SetText(const char* text)
{
    if (!text || !*text)
    {
        TextItemControl()->SetText("---");
        return;
    }

    float pixel = 1.f;
    UI().ClientToScreenScaledWidth(pixel);
    string256 shown;
    const size_t fits = TextItemControl()->GetFont()->CutToWidth(GetWidth() / pixel, text);
    xr_strncpy(shown, sizeof(shown), text, std::min(fits, sizeof(shown) - 1));
    TextItemControl()->SetText(shown);
}

void CUIEditKeyBind::InitKeyBind(Fvector2 pos, Fvector2 size)
{
    CUIStatic::SetWndPos(pos);
    CUIStatic::SetWndSize(size);

    if (!GetShapeSkin())
    {
        if (const SUIShapeSkin* skin = UITheme::Skin("field"))
            SetShapeSkin(std::make_unique<SUIShapeSkin>(*skin));
        else
        {
            for (const shared_str& texture : g_key_field->backs)
            {
                if (!CUITextureMaster::ItemExist(texture))
                    continue;
                InitTexture(texture.c_str());
                break;
            }
        }
    }
    if (!TextItemControl()->GetFont())
        TextItemControl()->SetFont(UI().Font().Find(g_key_field->font.c_str(), g_key_field->font_size));
    SetStretchTexture(true);
    SetEditMode(false);
}

u8 CUIEditKeyBind::ShapeLook() const
{
    return !IsEnabled() ? SUIShapeSkin::Disabled : m_isEditMode ? SUIShapeSkin::Checked :
        m_bCursorOverWindow ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal;
}

void CUIEditKeyBind::OnFocusLost()
{
    CUIStatic::OnFocusLost();
    if (m_isEditMode)
        SetEditMode(false);
}

void CUIEditKeyBind::Take(keyboard_key* key)
{
    m_keyboard = key;
    m_lost = false;
    SetEditMode(false);
    if (key)
        SendMessage2Group(m_group.c_str(), xr_string(m_action->action_name).append("=").append(key->key_name).c_str());
}

bool CUIEditKeyBind::OnMouseDown(int mouse_btn)
{
    if (m_isEditMode)
    {
        // the buttons of the mouse are the keyboard's; a gamepad presses its own
        if (!m_isGamepadBinds && !UIPadGlyph::InUse())
        {
            if (keyboard_key* key = DikToPtr(mouse_btn, true))
                Take(key);
        }
        return true;
    }

    if (mouse_btn == MOUSE_1 && m_bCursorOverWindow && m_action)
    {
        SetEditMode(true);
        return true;
    }
    return CUIStatic::OnMouseDown(mouse_btn);
}

bool CUIEditKeyBind::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (dik == MOUSE_1 || dik == MOUSE_2 || dik == MOUSE_3)
        return false;
    if (CUIStatic::OnKeyboardAction(dik, keyboard_action))
        return true;
    if (!m_isEditMode)
        return false;
    if (keyboard_action != WINDOW_KEY_PRESSED)
        return true;

    const bool of_gamepad = dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX;
    // The pause menu alone may have the key that leaves the old one.
    const bool leaves = dik == SDL_SCANCODE_ESCAPE || dik == XR_CONTROLLER_BUTTON_START ||
        (of_gamepad && !m_isGamepadBinds && IsBinded(kUI_BACK, dik, EKeyContext::UI));
    if (leaves && (m_action->id != kQUIT || of_gamepad != m_isGamepadBinds))
        SetEditMode(false);
    else if (dik == SDL_SCANCODE_DELETE)
        Take(nullptr);
    else if (of_gamepad == m_isGamepadBinds && !(of_gamepad && m_action->kind == EActionKind::Stick))
    {
        if (keyboard_key* key = DikToPtr(dik, true))
            Take(key);
    }
    return true;
}

bool CUIEditKeyBind::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (CUIStatic::OnControllerAction(axis, state, controller_action))
        return true;
    if (!m_isEditMode)
        return false;

    // The trigger that opened the cell is let go of after that, and a stick is for the actions it can do.
    const bool stick = axis == XR_CONTROLLER_AXIS_LEFT || axis == XR_CONTROLLER_AXIS_RIGHT;
    if (m_isGamepadBinds && controller_action == WINDOW_KEY_PRESSED && stick == (m_action->kind == EActionKind::Stick))
    {
        if (keyboard_key* key = DikToPtr(axis, true))
            Take(key);
    }
    return true;
}

void CUIEditKeyBind::Draw()
{
    CUIStatic::Draw();
    if (m_isEditMode)
        return;

    if (m_lost)
    {
        SUIShapeStyle cross;
        cross.kind = SUIShapeStyle::Kind::Cross;
        cross.border = g_key_field->cross_line;
        UITheme::Color("bad", cross.fill);
        const Fvector2 centre = GetAbsoluteCenterPos();
        const float half = GetHeight() * g_key_field->cross;
        const float wide = half * UI().get_current_kx();
        UIShape::Draw(Frect().set(centre.x - wide, centre.y - half, centre.x + wide, centre.y + half), cross);
    }
    else if (m_isGamepadBinds && m_keyboard)
        UIPadGlyph::Draw(m_keyboard->dik, GetAbsoluteCenterPos(), GetHeight() * g_key_field->sign);
}

void CUIEditKeyBind::SetEditMode(bool b)
{
    m_isEditMode = b;
    if (b || GetShapeSkin())
        TextureOn();
    else
        TextureOff();
    if (GetParent())
        GetParent()->SetKeyboardCapture(this, b);
    SayWhatEndsIt(b);
    SetValue();
    Stale();
}

void CUIEditKeyBind::SayWhatEndsIt(bool waits)
{
    auto* window = smart_cast<CUIDialogWnd*>(GetTop());
    if (!window)
        return;
    xr_vector<SHint> hints;
    if (waits)
    {
        const bool pad = UIPadGlyph::InUse();
        if (!pad)
            hints.push_back({ .key = SDL_SCANCODE_DELETE, .words = "st_da_key_remove" });
        hints.push_back({ .key = !pad ? SDL_SCANCODE_ESCAPE : m_isGamepadBinds ? int(XR_CONTROLLER_BUTTON_START) :
            GetActionDik(kUI_BACK, 2), .words = "st_pad_back", .order = u8(-1) });
    }
    window->SayInstead(std::move(hints));
}

void CUIEditKeyBind::AssignProps(const shared_str& entry, const shared_str& group)
{
    CUIOptionsItem::AssignProps(entry, group);
    m_group = group;
    m_action = ActionNameToPtr(entry.c_str());
}

void CUIEditKeyBind::SetValue()
{
    if (m_isEditMode)
        TextItemControl()->SetTextST("st_da_key_press");
    else if (m_lost || (m_keyboard && m_isGamepadBinds))
        TextItemControl()->SetText("");
    else
        SetText(m_keyboard ? KeyLocalName(*m_keyboard) : nullptr);
}

void CUIEditKeyBind::ShowOptValue()
{
    VERIFY(m_action);
    if (m_action)
        Hold(GetActionKey(m_action->id, m_isGamepadBinds ? 2 : m_primary ? 0 : 1));
}

void CUIEditKeyBind::SetDefaultOptValue()
{
    if (m_action)
        Hold(GetDefaultActionKey(m_action->id, m_isGamepadBinds ? 2 : m_primary ? 0 : 1));
}

void CUIEditKeyBind::Hold(keyboard_key* key)
{
    m_keyboard = key;
    m_lost = false;
    if (m_isEditMode)
        SetEditMode(false);
    SetValue();
    Stale();
}

void CUIEditKeyBind::SaveOptValue()
{
    CUIOptionsItem::SaveOptValue();
    const pcstr kind = m_isGamepadBinds ? "_gpad" : m_primary ? "" : "_sec";
    string256 command;
    if (m_keyboard)
        xr_sprintf(command, "bind%s %s %s", kind, m_action->action_name, m_keyboard->key_name);
    else
        xr_sprintf(command, "unbind%s %s", kind, m_action->action_name);
    Console->Execute(command);
}

void CUIEditKeyBind::SaveBackUpOptValue()
{
    CUIOptionsItem::SaveBackUpOptValue();
    m_opt_backup_value = m_keyboard;
}

void CUIEditKeyBind::UndoOptValue()
{
    m_keyboard = m_opt_backup_value;
    m_lost = false;
    SetValue();
    Stale();
    CUIOptionsItem::UndoOptValue();
}

bool CUIEditKeyBind::IsChangedOptValue() const
{
    return m_keyboard != m_opt_backup_value;
}

void CUIEditKeyBind::OnMessage(LPCSTR message)
{
    // "action=key": the action took the key
    const std::string_view text = message;
    const size_t equal = text.find('=');
    if (!m_keyboard || equal == std::string_view::npos || text.substr(equal + 1) != m_keyboard->key_name ||
        text.substr(0, equal) == m_action->action_name)
        return;

    // the same rule as the bind command's
    const game_action* other = ActionNameToPtr(xr_string(text.substr(0, equal)).c_str(), true);
    if (!other || CanShareKey(*m_action, *other))
        return;

    m_keyboard = nullptr;
    m_lost = true;
    SetValue();
    Stale();
}
