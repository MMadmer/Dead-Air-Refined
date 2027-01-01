////////////////////////////////////////////////////////////////////////////
// Module : line_edit_control.cpp
// Created : 21.02.2008
// Author : Evgeniy Sokolov
// Description : line edit control class implementation
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "line_edit_control.h"

#include "xrCore/os_clipboard.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xr_input.h"

#include "edit_actions.h"

#include <SDL3/SDL.h>

#include <span>

float g_console_sensitive = 0.15f;

namespace
{
struct Typing
{
    float held_from, repeats_faster;
    float longest_step, cursor_shown, cursor_period;

    void Read(const Tuning::Section& in)
    {
        in(held_from, "held_from");
        in(repeats_faster, "repeats_faster");
        in(longest_step, "longest_step");
        in(cursor_shown, "cursor_shown");
        in(cursor_period, "cursor_period");
    }
};
const Tuning::Table<Typing> g_typing{"engine_typing"};
} // namespace

namespace text_editor
{
static bool terminate_char(char c, bool check_space = false)
{
    switch (c)
    {
    case ' ': return check_space;
    case '(':
    case ')':
    case '{':
    case '}':
    case '[':
    case ']':
    case '<':
    case '>':
    case '\'':
    case '\"':
    case '=':
    case '+':
    case '-':
    case '*':
    case '\\':
    case '/':
    case '&':
    case '|':
    case '!':
    case '@':
    case '#':
    case '~':
    case '`':
    case '$':
    case '%':
    case '^':
    case ':':
    case ';':
    case '?':
    case ',':
    case '.':
    case '_': return true;
    }
    return false;
}

// -------------------------------------------------------------------------------------------------

line_edit_control::line_edit_control(size_t str_buffer_size)
{
    m_edit_str = nullptr;
    m_inserted = nullptr;
    m_undo_buf = nullptr;
    m_buf0 = nullptr;
    m_buf1 = nullptr;
    m_buf2 = nullptr;
    m_buf3 = nullptr;

    for (auto& action : m_actions)
        action = nullptr;

    init(str_buffer_size);

    update_key_states();
}

line_edit_control::~line_edit_control()
{
    xr_free(m_edit_str);
    xr_free(m_inserted);
    xr_free(m_undo_buf);
    xr_free(m_buf0);
    xr_free(m_buf1);
    xr_free(m_buf2);
    xr_free(m_buf3);

    // One action may answer several keys.
    std::sort(std::begin(m_actions), std::end(m_actions));
    for (Base*& action : std::span(std::begin(m_actions), std::unique(std::begin(m_actions), std::end(m_actions))))
        xr_delete(action);
}

void line_edit_control::update_key_states()
{
    m_key_state.zero();

    set_key_state(ks_LShift, pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT));
    set_key_state(ks_RShift, pInput->iGetAsyncKeyState(SDL_SCANCODE_RSHIFT));
    set_key_state(ks_LCtrl, pInput->iGetAsyncKeyState(SDL_SCANCODE_LCTRL));
    set_key_state(ks_RCtrl, pInput->iGetAsyncKeyState(SDL_SCANCODE_RCTRL));
    set_key_state(ks_LAlt, pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT));
    set_key_state(ks_RAlt, pInput->iGetAsyncKeyState(SDL_SCANCODE_RALT));
    set_key_state(ks_CapsLock, SDL_GetModState() & SDL_KMOD_CAPS);
}

void line_edit_control::clear_states()
{
    m_edit_str[0] = 0;
    clear_inserted();
    m_undo_buf[0] = 0;

    m_buf0[0] = 0;
    m_buf1[0] = 0;
    m_buf2[0] = 0;
    m_buf3[0] = 0;

    m_cur_pos = 0;
    m_inserted_pos = 0;
    m_select_start = 0;
    m_p1 = 0;
    m_p2 = 0;

    m_accel = 1.0f;
    m_cur_time = 0.0f;
    m_rep_time = 0.0f;
    m_last_frame_time = 0;
    m_last_key_time = 0.0f;
    m_last_changed_frame = 0;

    m_hold_mode = false;
    m_insert_mode = false;
    m_repeat_mode = false;
    m_mark = false;
    m_cursor_view = false;
    m_need_update = false;
    m_unselected_mode = false;

    update_key_states();
}

void line_edit_control::on_ir_capture()
{
    pInput->EnableTextInput();
}

void line_edit_control::on_ir_release()
{
    pInput->DisableTextInput();
}

void line_edit_control::init(size_t str_buffer_size, init_mode mode)
{
    m_buffer_size = str_buffer_size;
    clamp<size_t>(m_buffer_size, MIN_BUF_SIZE, MAX_BUF_SIZE);

    xr_free(m_edit_str);
    m_edit_str = (pstr)xr_malloc(m_buffer_size * sizeof(char));
    xr_free(m_inserted);
    m_inserted = (pstr)xr_malloc(m_buffer_size * sizeof(char));
    xr_free(m_undo_buf);
    m_undo_buf = (pstr)xr_malloc(m_buffer_size * sizeof(char));

    xr_free(m_buf0);
    m_buf0 = (pstr)xr_malloc(m_buffer_size * sizeof(char));
    xr_free(m_buf1);
    m_buf1 = (pstr)xr_malloc(m_buffer_size * sizeof(char));
    xr_free(m_buf2);
    m_buf2 = (pstr)xr_malloc(m_buffer_size * sizeof(char));
    xr_free(m_buf3);
    m_buf3 = (pstr)xr_malloc(m_buffer_size * sizeof(char));

    clear_states();

    for (auto& action : m_actions)
        xr_delete(action);

    m_current_mode = mode;
    if (mode == im_read_only)
    {
        assign_callback(SDL_SCANCODE_A, ks_Ctrl, MakeDelegate<&line_edit_control::select_all_buf>(this));
        assign_callback(SDL_SCANCODE_C, ks_Ctrl, MakeDelegate<&line_edit_control::copy_to_clipboard>(this));
        assign_callback(SDL_SCANCODE_INSERT, ks_Ctrl, MakeDelegate<&line_edit_control::copy_to_clipboard>(this));

        assign_callback(SDL_SCANCODE_HOME, ks_free, MakeDelegate<&line_edit_control::move_pos_home>(this));
        assign_callback(SDL_SCANCODE_END, ks_free, MakeDelegate<&line_edit_control::move_pos_end>(this));
        assign_callback(SDL_SCANCODE_LEFT, ks_free, MakeDelegate<&line_edit_control::move_pos_left>(this));
        assign_callback(SDL_SCANCODE_RIGHT, ks_free, MakeDelegate<&line_edit_control::move_pos_right>(this));
        assign_callback(SDL_SCANCODE_LEFT, ks_Ctrl, MakeDelegate<&line_edit_control::move_pos_left_word>(this));
        assign_callback(SDL_SCANCODE_RIGHT, ks_Ctrl, MakeDelegate<&line_edit_control::move_pos_right_word>(this));
    }
    else
    {
        assign_callback(SDL_SCANCODE_INSERT, ks_free, MakeDelegate<&line_edit_control::flip_insert_mode>(this));
        assign_callback(SDL_SCANCODE_A, ks_Ctrl, MakeDelegate<&line_edit_control::select_all_buf>(this));
        assign_callback(SDL_SCANCODE_Z, ks_Ctrl, MakeDelegate<&line_edit_control::undo_buf>(this));

        assign_callback(SDL_SCANCODE_C, ks_Ctrl, MakeDelegate<&line_edit_control::copy_to_clipboard>(this));
        assign_callback(SDL_SCANCODE_V, ks_Ctrl, MakeDelegate<&line_edit_control::paste_from_clipboard>(this));
        assign_callback(SDL_SCANCODE_X, ks_Ctrl, MakeDelegate<&line_edit_control::cut_to_clipboard>(this));

        assign_callback(SDL_SCANCODE_INSERT, ks_Ctrl, MakeDelegate<&line_edit_control::copy_to_clipboard>(this));
        assign_callback(SDL_SCANCODE_INSERT, ks_Shift, MakeDelegate<&line_edit_control::paste_from_clipboard>(this));
        assign_callback(SDL_SCANCODE_DELETE, ks_Shift, MakeDelegate<&line_edit_control::cut_to_clipboard>(this));

        assign_callback(SDL_SCANCODE_HOME, ks_free, MakeDelegate<&line_edit_control::move_pos_home>(this));
        assign_callback(SDL_SCANCODE_END, ks_free, MakeDelegate<&line_edit_control::move_pos_end>(this));
        assign_callback(SDL_SCANCODE_LEFT, ks_free, MakeDelegate<&line_edit_control::move_pos_left>(this));
        assign_callback(SDL_SCANCODE_RIGHT, ks_free, MakeDelegate<&line_edit_control::move_pos_right>(this));
        assign_callback(SDL_SCANCODE_LEFT, ks_Ctrl, MakeDelegate<&line_edit_control::move_pos_left_word>(this));
        assign_callback(SDL_SCANCODE_RIGHT, ks_Ctrl, MakeDelegate<&line_edit_control::move_pos_right_word>(this));

        assign_callback(SDL_SCANCODE_BACKSPACE, ks_free, MakeDelegate<&line_edit_control::delete_selected_back>(this));
        assign_callback(SDL_SCANCODE_DELETE, ks_free, MakeDelegate<&line_edit_control::delete_selected_forward>(this));
        assign_callback(SDL_SCANCODE_BACKSPACE, ks_Ctrl, MakeDelegate<&line_edit_control::delete_word_back>(this));
        assign_callback(SDL_SCANCODE_DELETE, ks_Ctrl, MakeDelegate<&line_edit_control::delete_word_forward>(this));

    } // if mode

    create_key_state(SDL_SCANCODE_LSHIFT, ks_LShift);
    create_key_state(SDL_SCANCODE_RSHIFT, ks_RShift);
    create_key_state(SDL_SCANCODE_LCTRL, ks_LCtrl);
    create_key_state(SDL_SCANCODE_RCTRL, ks_RCtrl);
    create_key_state(SDL_SCANCODE_LALT, ks_LAlt);
    create_key_state(SDL_SCANCODE_RALT, ks_RAlt);
}

void line_edit_control::create_key_state(int const dik, key_state state)
{
    Base* prev = m_actions[dik];
    m_actions[dik] = xr_new<text_editor::key_state_base>(state, prev);
}

void line_edit_control::assign_callback(int const dik, key_state state, Callback const& callback)
{
    VERIFY(dik < CInput::COUNT_KB_BUTTONS);
    Base* prev_action = m_actions[dik];
    m_actions[dik] = xr_new<text_editor::callback_base>(callback, state);
    m_actions[dik]->on_assign(prev_action);
}

void line_edit_control::insert_character(char c)
{
    VERIFY(m_inserted_pos < (m_buffer_size - 1 /*trailing zero*/));
    m_inserted[m_inserted_pos    ] = c;
    m_inserted[m_inserted_pos + 1] = 0;
    m_inserted_pos++;
}

void line_edit_control::clear_inserted() { m_inserted[0] = m_inserted[1] = 0; m_inserted_pos = 0; }
bool line_edit_control::empty_inserted() const { return m_inserted_pos == 0; }
void line_edit_control::set_edit(pcstr str)
{
    if (!str) // luabind maps Lua nil to null, and mod menus do pass nil here
        str = "";

    const size_t str_size = WholeCharacters(str, m_buffer_size - 1);
    xr_strncpy(m_edit_str, m_buffer_size, str, str_size);
    m_edit_str[str_size] = 0;

    m_cur_pos = str_size;
    m_select_start = m_cur_pos;
    m_accel = 1.0f;
    update_bufs();
}

bool line_edit_control::char_is_allowed(char c)
{
    if (m_current_mode == im_number_only)
    {
        switch (c)
        {
        case '7': case '8': case '9':
        case '4': case '5': case '6':
        case '1': case '2': case '3':
        case '0': case '-': case '+':
            return true;
        default:
            return false;
        }
    }
    switch (c)
    {
    case '\'': case '\"': // ' and "
    case '\\': case '/':  // \ and /
    case '<': case '>':   // < and >
    case '?': case '|':   // ? and |
    case ';': case ':':   // ; and :
    case '@': case '#':   // @ and #
    case '$': case '%':   // $ and %
    case '^': case '&':   // ^ and &
    case '*': case '=':   // * and =
        return m_current_mode != im_file_name_mode;
    }
    return true;
}

// ========================================================

void line_edit_control::on_key_press(int dik)
{
    if (CInput::COUNT_KB_BUTTONS <= dik)
    {
        return;
    }
    if (!m_hold_mode)
    {
        m_last_key_time = 0.0f;
        m_accel = 1.0f;
    }
    m_mark = true;

    clamp_cur_pos();
    clear_inserted();
    compute_positions();

    if (m_actions[dik])
    {
        m_actions[dik]->on_key_press(this);
    }
    // ===========
    if (dik == SDL_SCANCODE_LCTRL || dik == SDL_SCANCODE_RCTRL)
    {
        m_mark = false;
    }

    m_edit_str[m_buffer_size - 1] = 0;
    clamp_cur_pos();

    add_inserted_text();
    if (m_mark && (!get_key_state(ks_Shift) || !empty_inserted()))
    {
        m_select_start = m_cur_pos;
    }
    compute_positions();

    m_repeat_mode = false;
    m_rep_time = 0.0f;

    update_key_states();
    update_bufs();
}

// -------------------------------------------------------------------------------------------------

void line_edit_control::on_text_input(const char *text)
{
    clamp_cur_pos();
    clear_inserted();
    compute_positions();

    xr_string typed = Utf8ToPage(text);
    std::erase_if(typed, [this](const char c) { return !char_is_allowed(c); });
    typed.resize(WholeCharacters(typed, m_buffer_size - 1));
    for (const char c : typed)
        insert_character(c);
    add_inserted_text();

    m_edit_str[m_buffer_size - 1] = 0;
    m_select_start = m_cur_pos;

    update_bufs();
}

// -------------------------------------------------------------------------------------------------

void line_edit_control::on_key_hold(int dik)
{
    update_key_states();
    update_bufs();
    switch (dik)
    {
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT: return; break;
    }

    if (m_repeat_mode && m_last_key_time > g_typing->held_from * g_console_sensitive)
    {
        float buf_time = m_rep_time;
        m_hold_mode = true;

        on_key_press(dik);

        m_hold_mode = false;
        m_rep_time = buf_time;
    }
}

void line_edit_control::on_key_release(int dik)
{
    m_accel = 1.0f;
    m_rep_time = 0.0f;
    m_last_key_time = 0.0f;

    update_key_states();
    update_bufs();
}

void line_edit_control::on_frame()
{
    update_key_states();

    const auto fr_time = Device.dwTimeContinual;
    float dt = (fr_time - m_last_frame_time) * 0.001f;
    if (dt > g_typing->longest_step)
    {
        dt = g_typing->longest_step;
    }
    m_last_frame_time = fr_time;
    m_cur_time += dt;

    m_cursor_view = true;
    if (m_cur_time > g_typing->cursor_shown)
    {
        m_cursor_view = false;
    }
    if (m_cur_time > g_typing->cursor_period)
    {
        m_cur_time = 0.0f;
    }

    m_rep_time += dt * m_accel;
    if (m_rep_time > g_console_sensitive) // 0.2
    {
        m_rep_time = 0.0f;
        m_repeat_mode = true;
        m_accel += g_typing->repeats_faster;
    }
    m_last_key_time += dt;

    if (m_last_changed_frame + 1 < Device.dwFrame)
    {
        m_need_update = false;
    }

}

void line_edit_control::update_bufs()
{
    // separate_buffer
    m_buf0[0] = 0;
    m_buf1[0] = 0;
    m_buf2[0] = 0;
    m_buf3[0] = 0;

    const size_t edit_size = xr_strlen(m_edit_str);
    const size_t ds = m_cursor_view && m_insert_mode ? CharacterAfter(m_edit_str, m_p2) - m_p2 : 0;
    xr_strncpy(m_buf0, m_buffer_size, m_edit_str, m_cur_pos);
    xr_strncpy(m_buf1, m_buffer_size, m_edit_str, m_p1);
    xr_strncpy(m_buf2, m_buffer_size, m_edit_str + m_p1, m_p2 - m_p1 + ds);
    xr_strncpy(m_buf3, m_buffer_size, m_edit_str + m_p2 + ds, edit_size - m_p2 - ds);

    m_need_update = true;
    m_last_changed_frame = Device.dwFrame;
}

void line_edit_control::add_inserted_text()
{
    if (empty_inserted())
    {
        return;
    }

    const size_t old_edit_size = xr_strlen(m_edit_str);
    for (size_t i = 0; i < old_edit_size; ++i)
    {
        if ((m_edit_str[i] == '\n') || (m_edit_str[i] == '\t'))
        {
            m_edit_str[i] = ' ';
        }
    }

    const ScratchScope scratch;
    const pstr buf = static_cast<pstr>(scratch.take(m_buffer_size + 1, alignof(char)));

    xr_strncpy(buf, m_buffer_size, m_edit_str, m_p1); // part 1
    xr_strncpy(m_undo_buf, m_buffer_size, m_edit_str + m_p1, m_p2 - m_p1);

    size_t new_size = xr_strlen(m_inserted);
    if (m_buffer_size - 1 < m_p1 + new_size)
    {
        new_size = WholeCharacters(m_inserted, m_buffer_size - 1 - m_p1);
        m_inserted[new_size] = 0;
    }
    xr_strncpy(buf + m_p1, m_buffer_size - m_p1, m_inserted, _min(new_size, m_buffer_size - m_p1)); // part 2

    const size_t ds = m_insert_mode ? CharacterAfter(m_edit_str, m_p2) - m_p2 : 0;
    xr_strncpy(buf + m_p1 + new_size, m_buffer_size - (m_p1 + new_size), m_edit_str + m_p2 + ds,
        _min(old_edit_size - m_p2 - ds, m_buffer_size - m_p1 - new_size)); // part 3
    buf[m_buffer_size] = 0;

    const size_t szn = m_p1 + new_size + old_edit_size - m_p2 - ds;
    if (szn < m_buffer_size)
    {
        xr_strncpy(m_edit_str, m_buffer_size, buf, szn); // part 1+2+3
        m_edit_str[m_buffer_size - 1] = 0;
        m_cur_pos = m_p1 + new_size;
    }
    clamp_cur_pos();
}

//------------------------------------------------

void line_edit_control::copy_to_clipboard()
{
    if (m_p1 >= m_p2)
    {
        return;
    }
    const pcstr selected = m_edit_str + m_p1;
    os_clipboard::copy_to_clipboard(xr_string(selected, strnlen(selected, m_p2 - m_p1)).c_str());
    m_mark = false;
}

void line_edit_control::paste_from_clipboard()
{
    os_clipboard::paste_from_clipboard(m_inserted, m_buffer_size - 1);
    m_inserted_pos += xr_strlen(m_inserted);
}
void line_edit_control::cut_to_clipboard()
{
    copy_to_clipboard();
    delete_selected_forward();
}

// =================================================================================================

void line_edit_control::undo_buf()
{
    xr_strcpy(m_inserted, m_buffer_size, m_undo_buf);
    m_undo_buf[0] = 0;
}

void line_edit_control::select_all_buf()
{
    m_select_start = 0;
    m_cur_pos = xr_strlen(m_edit_str);
    m_mark = false;
}

void line_edit_control::flip_insert_mode() { m_insert_mode = !m_insert_mode; }
void line_edit_control::delete_selected_back() { delete_selected(true); }
void line_edit_control::delete_selected_forward() { delete_selected(false); }
void line_edit_control::delete_selected(bool back)
{
    clamp_cur_pos();
    const size_t edit_len = xr_strlen(m_edit_str);
    if (edit_len > 0)
    {
        if (back)
        {
            const size_t dp = m_p1 == m_p2 ? m_p1 - CharacterBefore(m_edit_str, m_p1) : 0;
            xr_strncpy(m_undo_buf, m_buffer_size, m_edit_str + m_p1 - dp, m_p2 - m_p1 + dp);
            xr_strncpy(m_edit_str + m_p1 - dp, m_buffer_size - (m_p1 - dp), m_edit_str + m_p2, edit_len - m_p2);
            m_cur_pos = m_p1 - dp;
        }
        else
        {
            const size_t dn = m_p1 == m_p2 ? CharacterAfter(m_edit_str, m_p2) - m_p2 : 0;
            xr_strncpy(m_undo_buf, m_buffer_size, m_edit_str + m_p1, m_p2 - m_p1 + dn);
            xr_strncpy(m_edit_str + m_p1, m_buffer_size - m_p1, m_edit_str + m_p2 + dn, edit_len - m_p2 - dn);
            m_cur_pos = m_p1;
        }
        clamp_cur_pos();
    }
    m_select_start = m_cur_pos;
}

void line_edit_control::delete_word_back()
{
    bool const left_shift = get_key_state(ks_LShift);
    bool const right_shift = get_key_state(ks_RShift);
    set_key_state(ks_Shift, true);

    move_pos_left_word();
    compute_positions();
    delete_selected(true);

    set_key_state(ks_LShift, left_shift);
    set_key_state(ks_RShift, right_shift);
}

void line_edit_control::delete_word_forward()
{
    set_key_state(ks_Shift, true);
    move_pos_right_word();
    compute_positions();
    delete_selected(false);
    set_key_state(ks_Shift, false);
}

void line_edit_control::move_pos_home() { m_cur_pos = 0; }
void line_edit_control::move_pos_end() { m_cur_pos = xr_strlen(m_edit_str); }
void line_edit_control::move_pos_left() { m_cur_pos = CharacterBefore(m_edit_str, m_cur_pos); }
void line_edit_control::move_pos_right() { m_cur_pos = CharacterAfter(m_edit_str, m_cur_pos); }
void line_edit_control::move_pos_left_word()
{
    size_t i = m_cur_pos > 0 ? m_cur_pos - 1 : 0;

    while (i > 0 && m_edit_str[i] == ' ')
        --i;

    if (i > 0 && !terminate_char(m_edit_str[i]))
    {
        while (i > 0 && !terminate_char(m_edit_str[i], true))
            --i;

        if (i > 0)
            ++i;
    }

    m_cur_pos = i;
}

void line_edit_control::move_pos_right_word()
{
    const size_t edit_len = xr_strlen(m_edit_str);
    size_t i = m_cur_pos + 1;

    while (i < edit_len && !terminate_char(m_edit_str[i], true))
        ++i;

    while (i < edit_len && m_edit_str[i] == ' ')
        ++i;

    m_cur_pos = i;
}

void line_edit_control::compute_positions()
{
    m_p1 = m_cur_pos;
    m_p2 = m_cur_pos;

    if (m_unselected_mode)
        return;

    if (m_cur_pos > m_select_start)
        m_p1 = m_select_start;

    else if (m_cur_pos < m_select_start)
        m_p2 = m_select_start;
}

void line_edit_control::clamp_cur_pos() { clamp<size_t>(m_cur_pos, 0, xr_strlen(m_edit_str)); }

} // namespace text_editor
