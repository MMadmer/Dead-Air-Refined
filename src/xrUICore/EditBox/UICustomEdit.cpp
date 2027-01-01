#include "pch.hpp"
#include "xrUICore/Static/UIShapeStyle.h"
#include "UICustomEdit.h"
#include "Lines/UILines.h"
#include "xrCore/Tuning.h"
#include "xrEngine/line_edit_control.h"
#include "xrEngine/xr_input.h"

namespace
{
struct EditField
{
    float wheel_lines, cursor_down;
    shared_str cursor;

    void Read(const Tuning::Section& in)
    {
        in(wheel_lines, "wheel_lines");
        in(cursor_down, "cursor_down");
        in(cursor, "cursor");
    }
};
const Tuning::Table<EditField> g_edit_field{"engine_edit_field"};
} // namespace

// XXX: replace u32 and int with size_t

CUICustomEdit::CUICustomEdit() : CUIStatic("CUICustomEdit")
{
    m_editor_control = xr_new<text_editor::line_edit_control>(EDIT_BUF_SIZE);
    Init(EDIT_BUF_SIZE);

    TextItemControl()->SetVTextAlignment(valCenter);
    TextItemControl()->SetTextComplexMode(false);
    TextItemControl()->SetColoringMode(false);
    TextItemControl()->SetCutWordsMode(true);
    TextItemControl()->SetUseNewLineMode(false);

    m_out_str[0] = '\0';
    m_dx_cur = 0.0f;
    m_read_mode = false;
    m_force_update = true;
    m_last_key_state_time = 0;
    m_next_focus_capturer = nullptr;

    UI().Focus().RegisterFocusable(this);
}

CUICustomEdit::~CUICustomEdit()
{
    if (s_focused == this)
        s_focused = nullptr;
    xr_delete(m_editor_control);
    UI().Focus().UnregisterFocusable(this);
}

text_editor::line_edit_control& CUICustomEdit::ec()
{
    VERIFY(m_editor_control);
    return *m_editor_control;
}

text_editor::line_edit_control const& CUICustomEdit::ec() const
{
    VERIFY(m_editor_control);
    return *m_editor_control;
}

void CUICustomEdit::Register_callbacks()
{
    ec().assign_callback(SDL_SCANCODE_ESCAPE, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_escape>(this));
    ec().assign_callback(SDL_SCANCODE_RETURN, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_commit>(this));
    ec().assign_callback(SDL_SCANCODE_KP_ENTER, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_commit>(this));
    ec().assign_callback(SDL_SCANCODE_GRAVE, text_editor::ks_free, MakeDelegate<&CUICustomEdit::nothing>(this));
    ec().assign_callback(SDL_SCANCODE_TAB, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_tab>(this));
}

void CUICustomEdit::Init(u32 max_char_count, bool number_only_mode, bool read_mode, bool fn_mode)
{
    if (read_mode)
    {
        m_editor_control->init(max_char_count, text_editor::im_read_only);
        m_editor_control->set_selected_mode(true);
        m_read_mode = true;
    }
    else
    {
        if (number_only_mode)
        {
            m_editor_control->init(max_char_count, text_editor::im_number_only);
        }
        else if (fn_mode)
        {
            m_editor_control->init(max_char_count, text_editor::im_file_name_mode);
        }
        else
        {
            m_editor_control->init(max_char_count);
        }
        m_editor_control->set_selected_mode(false);
        m_read_mode = false;
    }

    Register_callbacks();
    ClearText();

    m_bInputFocus = false;
}

void CUICustomEdit::InitCustomEdit(Fvector2 pos, Fvector2 size)
{
    inherited::SetWndPos(pos);
    inherited::SetWndSize(size);
}

void CUICustomEdit::SetPasswordMode(bool mode) { TextItemControl()->SetPasswordMode(mode); }

void CUICustomEdit::SetMultilineMode(bool mode)
{
    m_multiline = mode;
    TextItemControl()->SetVTextAlignment(mode ? valTop : valCenter);
    TextItemControl()->SetTextComplexMode(mode);
    TextItemControl()->SetCutWordsMode(!mode);
    TextItemControl()->SetUseNewLineMode(mode);

    if (mode)
    {
        ec().assign_callback(SDL_SCANCODE_RETURN, text_editor::ks_free, MakeDelegate<&CUICustomEdit::insert_newline>(this));
        ec().assign_callback(
            SDL_SCANCODE_KP_ENTER, text_editor::ks_free, MakeDelegate<&CUICustomEdit::insert_newline>(this));
    }
    else
    {
        ec().assign_callback(SDL_SCANCODE_RETURN, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_commit>(this));
        ec().assign_callback(
            SDL_SCANCODE_KP_ENTER, text_editor::ks_free, MakeDelegate<&CUICustomEdit::press_commit>(this));
    }
    m_force_update = true;
}

void CUICustomEdit::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    //кто-то другой захватил клавиатуру
    if (msg == WINDOW_KEYBOARD_CAPTURE_LOST && m_bInputFocus)
    {
        CaptureFocus(false);
        GetMessageTarget()->SendMessage(this, EDIT_TEXT_COMMIT, nullptr);
    }
}

bool CUICustomEdit::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    //	if (m_bFocusByDbClick)
    {
        if (mouse_action == WINDOW_LBUTTON_DB_CLICK && !m_bInputFocus)
        {
            CaptureFocus(true);
        }
    }

    if (mouse_action == WINDOW_LBUTTON_DOWN && !m_bInputFocus)
    {
        CaptureFocus(true);
    }

    if (m_multiline && (mouse_action == WINDOW_MOUSE_WHEEL_UP || mouse_action == WINDOW_MOUSE_WHEEL_DOWN))
    {
        float line = TextItemControl()->m_pFont->CurrentHeight_();
        UI().ClientToScreenScaledHeight(line);
        m_scroll += (mouse_action == WINDOW_MOUSE_WHEEL_DOWN ? g_edit_field->wheel_lines : -g_edit_field->wheel_lines) * line;
        Stale();
        return true;
    }
    return false;
}

bool CUICustomEdit::ScrollAt(const Fvector2& /*at*/, const float by)
{
    if (!m_multiline)
        return false;
    m_scroll += by;
    Stale();
    return true;
}

bool CUICustomEdit::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (!m_bInputFocus)
        return false;

    Stale();
    switch (keyboard_action)
    {
    case WINDOW_KEY_PRESSED:
        ec().on_key_press(dik);
        return true;

    case WINDOW_KEY_HOLD:
        ec().on_key_hold(dik);
        return true;

    case WINDOW_KEY_RELEASED:
        ec().on_key_release(dik);
        return true;
    default: break;
    }

    return false;
}

bool CUICustomEdit::OnTextInput(pcstr text)
{
    if (!m_bInputFocus)
        return false;

    ec().on_text_input(text);
    Stale();
    return true;
}

void CUICustomEdit::Update()
{
    ec().on_frame();

    if (!ec().get_key_state(text_editor::ks_force))
    {
        m_last_key_state_time = Device.dwTimeGlobal;
    }
    if (ec().need_update())
        Stale();

    inherited::Update();
}

// Lines of a multiline box end as far from its right edge as they begin from the left one.
void CUICustomEdit::DrawText()
{
    if (!m_multiline)
    {
        inherited::DrawText();
        return;
    }
    CUILines* lines = TextItemControl();
    const Fvector2 room{std::max(GetWidth() - 2.f * lines->GetTextOffset().x, 1.f), GetHeight()};
    if (!fsimilar(lines->m_wndSize.x, room.x) || !fsimilar(lines->m_wndSize.y, room.y))
    {
        lines->m_wndSize = room;
        lines->ParseText(true);
    }
    Fvector2 at;
    GetAbsolutePos(at);
    lines->Draw(at.x, at.y);
}

void CUICustomEdit::Draw()
{
    Fvector2 pos, out;
    GetAbsolutePos(pos);
    CGameFont* font = TextItemControl()->m_pFont;

    if (m_multiline)
    {
        CUILines* lines = TextItemControl();
        xr_string displayed = ec().str_edit();
        const size_t cursor = ec().cursor_position();
        if (m_bInputFocus)
            displayed.insert(cursor, 1, '_');

        if (m_text_top < 0.f)
            m_text_top = lines->GetTextOffset().y;
        float line = font->CurrentHeight_();
        UI().ClientToScreenScaledHeight(line);
        const float box = std::max(GetHeight() - 2.f * m_text_top, line);

        // Text taller than the box scrolls, and the line with the cursor stays in it: typed past
        // the bottom, the text went on under the buttons. Followed only when the cursor or the
        // text moved, so the wheel can look elsewhere in between.
        if (cursor != m_follow_cursor || displayed.size() != m_follow_length)
        {
            m_follow_cursor = cursor;
            m_follow_length = displayed.size();
            lines->SetText(displayed.substr(0, cursor + (m_bInputFocus ? 1 : 0)).c_str());
            const float to_cursor = std::max(lines->GetVisibleHeight(), line);
            if (to_cursor - m_scroll > box)
                m_scroll = to_cursor - box;
            if (to_cursor - line < m_scroll)
                m_scroll = to_cursor - line;
        }

        lines->SetText(displayed.c_str());
        m_scroll = std::clamp(m_scroll, 0.f, std::max(lines->GetVisibleHeight() - box, 0.f));
        lines->SetTextOffset({lines->GetTextOffset().x, m_text_top - m_scroll});

        // Strings other windows queued in this font go out first, or the clip would take them too.
        font->OnRender();
        Frect rect;
        GetAbsoluteRect(rect);
        UI().PushScissor(rect);
        inherited::Draw();
        font->OnRender();
        UI().PopScissor();
        return;
    }

    if (ec().need_update() || m_force_update)
    {
        float ui_width = GetWidth();

        LPCSTR cursor_str = ec().str_before_cursor();
        const size_t cursor_str_size = xr_strlen(cursor_str);

        LPCSTR istr = cursor_str;
        float str_length = font->SizeOf_(istr);
        UI().ClientToScreenScaledWidth(str_length);

        u32 ix = 0;
        while ((str_length > ui_width) && (ix < cursor_str_size))
        {
            istr = cursor_str + ix;
            str_length = font->SizeOf_(istr);
            UI().ClientToScreenScaledWidth(str_length);
            ix = u32(CharacterAfter(cursor_str, ix));
        }
        istr = cursor_str + ix;
        LPCSTR astr = ec().str_edit() + ix;
        const size_t str_size = xr_strlen(ec().str_edit());

        u32 jx = u32(CharacterAfter(astr, 0));
        xr_strncpy(m_out_str, sizeof(m_out_str), astr, jx);

        str_length = font->SizeOf_(m_out_str);
        UI().ClientToScreenScaledWidth(str_length);

        while ((str_length < ui_width) && (jx < str_size - ix))
        {
            xr_strncpy(m_out_str, sizeof(m_out_str), astr, jx);
            str_length = font->SizeOf_(m_out_str);
            UI().ClientToScreenScaledWidth(str_length);
            jx = u32(CharacterAfter(astr, jx));
        }
        xr_strncpy(m_out_str, sizeof(m_out_str), astr, jx);

        TextItemControl()->SetText(m_out_str);

        if (TextItemControl()->IsPasswordMode())
        {
            m_dx_cur = font->SizeOf_(xr_string(CharacterCount(istr), '*').c_str()); // cursor_str
        }
        else
            m_dx_cur = font->SizeOf_(istr); // cursor_str

        m_force_update = false;
    }

    inherited::Draw();

    if (m_bInputFocus) // draw cursor here
    {
        out.x = pos.x + 0.0f + TextItemControl()->GetTextOffset().x + TextItemControl()->GetIndentByAlign();
        out.y = pos.y + g_edit_field->cursor_down + TextItemControl()->GetTextOffset().y + TextItemControl()->GetVIndentByAlign();
        UI().ClientToScreenScaled(out);

        out.x += m_dx_cur; // cursor_str

        font->Out(out.x, out.y, "%s", g_edit_field->cursor.c_str());
    }
    font->OnRender();
}

void CUICustomEdit::Show(bool status)
{
    m_force_update = true;
    inherited::Show(status);
}

void CUICustomEdit::ClearText() { SetText(""); }
void CUICustomEdit::SetText(LPCSTR str)
{
    ec().set_edit(str);
    Stale();
}
LPCSTR CUICustomEdit::GetText() const { return ec().str_edit(); }
void CUICustomEdit::Enable(bool status)
{
    inherited::Enable(status);
    if (!status)
    {
        GetMessageTarget()->SendMessage(this, WINDOW_KEYBOARD_CAPTURE_LOST);
    }
}

// =======================================================

void CUICustomEdit::nothing(){};
void CUICustomEdit::insert_newline() { ec().insert_character('\n'); }

void CUICustomEdit::press_escape()
{
    if (xr_strlen(ec().str_edit()) != 0)
    {
        if (!m_read_mode)
        {
            ec().set_edit("");
        }
    }
    else
    {
        CaptureFocus(false);
        GetParent()->SetKeyboardCapture(this, false);
        GetMessageTarget()->SendMessage(this, EDIT_TEXT_CANCEL, nullptr);
    }
}

void CUICustomEdit::press_commit()
{
    CaptureFocus(false);
    GetParent()->SetKeyboardCapture(this, false);
    GetMessageTarget()->SendMessage(this, EDIT_TEXT_COMMIT, nullptr);
}

void CUICustomEdit::press_tab()
{
    if (!m_next_focus_capturer)
        return;

    CaptureFocus(false);
    GetParent()->SetKeyboardCapture(this, false);
    GetMessageTarget()->SendMessage(this, EDIT_TEXT_COMMIT, nullptr);
    GetParent()->SetKeyboardCapture(m_next_focus_capturer, true);
    m_next_focus_capturer->CaptureFocus(true);
}

void CUICustomEdit::CaptureFocus(bool bCapture)
{
    if (bCapture)
    {
        GetParent()->SetKeyboardCapture(this, true);
        ec().on_ir_capture();
    }
    else
    {
        ec().on_ir_release();
    }

    m_bInputFocus = bCapture;
    StayAwake(bCapture);
    Stale();
    if (bCapture)
        s_focused = this;
    else if (s_focused == this)
        s_focused = nullptr;
}

u8 CUICustomEdit::ShapeLook() const
{
    if (!m_bIsEnabled)
        return SUIShapeSkin::Disabled;
    if (m_bInputFocus)
        return SUIShapeSkin::Checked;
    return m_bCursorOverWindow ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal;
}

xr_string CUICustomEdit::SpokenValue() const
{
    const pcstr text = m_pTextControl && !m_pTextControl->IsPasswordMode() ? m_pTextControl->GetText() : nullptr;
    return text ? text : "";
}
