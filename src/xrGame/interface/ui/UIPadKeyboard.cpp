// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/ui/UIPadKeyboard.h"

#include "interface/ui/UIDialogWnd.h"
#include "xrCore/Text/CodePage.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/EditBox/UICustomEdit.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
constexpr std::u32string_view latin[] = { U"1234567890-_", U"qwertyuiop.,", U"asdfghjkl'!?", U"zxcvbnm()+/:" };
constexpr std::u32string_view russian[] = { U"1234567890-_",
    U"\u0439\u0446\u0443\u043A\u0435\u043D\u0433\u0448\u0449\u0437\u0445\u044A",
    U"\u0444\u044B\u0432\u0430\u043F\u0440\u043E\u043B\u0434\u0436\u044D\u0451",
    U"\u044F\u0447\u0441\u043C\u0438\u0442\u044C\u0431\u044E.,!" };

constexpr float Cell = 40.f, Gap = 3.f, Pad = 12.f, Legend = 34.f;

char32_t capital(char32_t c)
{
    if ((c >= U'a' && c <= U'z') || (c >= 0x430 && c <= 0x44F))
        return c - 32;
    return c == 0x451 ? 0x401 : c;
}

// the code page of the game's fonts
char typed(char32_t c)
{
    char byte = '?';
    ByteOf(c, CodePage::Cyrillic, byte);
    return byte;
}

u32 themed(pcstr name, u32 fallback)
{
    UITheme::Color(name, fallback);
    return fallback;
}

void box(const Frect& rect, u32 fill, u32 line, float border, float radius)
{
    SUIShapeStyle style;
    style.fill = fill;
    style.line = line;
    style.border = border;
    style.radius = radius;
    UIShape::Draw(rect, style);
}
} // namespace

bool CUIPadKeyboard::Shown(const CUIDialogWnd& window)
{
    const CUIWindow* edit = UIPadGlyph::InUse() ? CUICustomEdit::Focused() : nullptr;
    while (edit && edit->IsShown() && edit != &window)
        edit = edit->GetParent();
    return edit == &window;
}

// The letters of the game's language come first.
bool CUIPadKeyboard::Russian() const
{
    const shared_str current = StringTable().GetCurrentLanguage();
    const std::string_view language = current ? current.c_str() : "";
    const bool cyrillic = language == "rus" || language == "ukr" || language == "bel";
    return cyrillic != m_other_alphabet;
}

char32_t CUIPadKeyboard::Letter(int row, int column) const
{
    const char32_t c = (Russian() ? russian : latin)[row][column];
    return m_capital ? capital(c) : c;
}

void CUIPadKeyboard::Write(CUIDialogWnd& window) const
{
    const char32_t c = Letter(m_row, m_column);
    const char utf8[] = { c < 0x80 ? char(c) : char(0xC0 | (c >> 6)), c < 0x80 ? '\0' : char(0x80 | (c & 0x3F)), '\0' };
    window.OnTextInput(utf8);
}

void CUIPadKeyboard::Move(const Fvector2& way)
{
    m_column = (m_column + (way.x > 0.5f) - (way.x < -0.5f) + Columns) % Columns;
    m_row = (m_row + (way.y > 0.5f) - (way.y < -0.5f) + Rows) % Rows;
}

bool CUIPadKeyboard::Press(CUIDialogWnd& window, int key)
{
    m_next_repeat = Device.ContinualSeconds() + 0.4f;
    switch (GetBindedAction(key, EKeyContext::UI))
    {
    case kUI_ACCEPT: Write(window); break;
    case kUI_ACTION_1:
        window.OnKeyboardAction(SDL_SCANCODE_BACKSPACE, WINDOW_KEY_PRESSED);
        window.OnKeyboardAction(SDL_SCANCODE_BACKSPACE, WINDOW_KEY_RELEASED);
        break;
    case kUI_ACTION_2: window.OnTextInput(" "); break;
    case kUI_TAB_PREV: m_capital = !m_capital; break;
    case kUI_TAB_NEXT: m_other_alphabet = !m_other_alphabet; break;
    case kUI_BACK: CUICustomEdit::Focused()->Commit(); break;
    default:
        if (GetBindedAction(key) != kQUIT)
            return false;
        CUICustomEdit::Focused()->Commit();
    }
    return true;
}

void CUIPadKeyboard::Hold(CUIDialogWnd& window, int key)
{
    const EGameActions action = GetBindedAction(key, EKeyContext::UI);
    if (Device.ContinualSeconds() < m_next_repeat ||
        (action != kUI_ACTION_1 && action != kUI_ACCEPT && action != kUI_ACTION_2))
        return;
    Press(window, key);
    m_next_repeat = Device.ContinualSeconds() + 0.07f;
}

void CUIPadKeyboard::Draw() const
{
    const float kx = UI().get_current_kx();
    const float width = (Columns * (Cell + Gap) - Gap + Pad * 2.f) * kx, height = Rows * (Cell + Gap) - Gap + Pad * 2.f + Legend;
    Frect edit;
    CUICustomEdit::Focused()->GetAbsoluteRect(edit);
    const Fvector2 at = { (UI_BASE_WIDTH - width) * 0.5f, edit.rb.y > UI_BASE_HEIGHT - height - 40.f ? 24.f : UI_BASE_HEIGHT - height - 24.f };

    const u32 panel = themed("panel", 0xFA15120F), edge = themed("panel_edge", 0xFF4C443A), key_fill = themed("tool_fill", 0xFF1C1915);
    const u32 key_line = themed("tool_line", 0xFF3F382F), accent = themed("accent", 0xFFD4913A), dark = themed("text_dark", 0xFF14110E);
    const u32 text = themed("text", 0xFFE6D8BF);

    // the words of the window under it are drawn first
    UI().RenderFont();
    box(Frect().set(at.x, at.y, at.x + width, at.y + height), panel, edge, 1.f, 6.f);

    CGameFont* font = UI().Font().pFontLetterica25;
    font->SetAligment(CGameFont::alCenter);
    const float rise = font->CurrentHeight_() * 0.5f;
    for (int row = 0; row < Rows; ++row)
    {
        for (int column = 0; column < Columns; ++column)
        {
            const Fvector2 corner = { at.x + (Pad + column * (Cell + Gap)) * kx, at.y + Pad + row * (Cell + Gap) };
            const bool chosen = row == m_row && column == m_column;
            box(Frect().set(corner.x, corner.y, corner.x + Cell * kx, corner.y + Cell), chosen ? accent : key_fill,
                chosen ? accent : key_line, 1.f, 4.f);
            font->SetColor(chosen ? dark : text);
            font->Out(UI().ClientToScreenScaledX(corner.x + Cell * kx * 0.5f), UI().ClientToScreenScaledY(corner.y + Cell * 0.5f) - rise,
                "%c", typed(Letter(row, column)));
        }
    }

    constexpr std::pair<EGameActions, pcstr> hints[] = { { kUI_ACCEPT, "st_pad_write" }, { kUI_ACTION_1, "st_pad_erase" },
        { kUI_ACTION_2, "st_pad_space" }, { kUI_TAB_PREV, "st_pad_case" }, { kUI_TAB_NEXT, "st_pad_alphabet" }, { kUI_BACK, "st_pad_done" } };
    Fvector2 left = { at.x + Pad * kx, at.y + height - Pad * 0.5f - Legend * 0.5f };
    for (const auto& [action, words] : hints)
        left.x += UIPadGlyph::DrawHint(GetActionDik(action, 2), StringTable().translate(words).c_str(), left, 20.f) + 10.f * kx;
}
