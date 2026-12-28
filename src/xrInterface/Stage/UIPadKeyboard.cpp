// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/UIPadKeyboard.h"

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Text/CodePage.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/EditBox/UICustomEdit.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/XML/UIXmlInitBase.h"

#include <array>

namespace
{
constexpr std::u32string_view latin[] = { U"1234567890-_", U"qwertyuiop.,", U"asdfghjkl'!?", U"zxcvbnm()+/:" };
constexpr std::u32string_view russian[] = { U"1234567890-_",
    U"\u0439\u0446\u0443\u043A\u0435\u043D\u0433\u0448\u0449\u0437\u0445\u044A",
    U"\u0444\u044B\u0432\u0430\u043F\u0440\u043E\u043B\u0434\u0436\u044D\u0451",
    U"\u044F\u0447\u0441\u043C\u0438\u0442\u044C\u0431\u044E.,!" };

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

// The sign of the gamepad's button that does an action.
class CUIPadSign final : public CUIWindow
{
    const EGameActions m_action;

public:
    explicit CUIPadSign(EGameActions action) : CUIWindow("CUIPadSign"), m_action(action) {}

    void Draw() override
    {
        CUIWindow::Draw();
        UIPadGlyph::Draw(GetActionDik(m_action, 2), GetAbsoluteCenterPos(), GetHeight());
    }

    pcstr GetDebugType() override { return "CUIPadSign"; }
};

// None: the layout has no such node.
CUIStatic* add_part(CUIXml& xml, pcstr path, CUIWindow& board)
{
    if (!xml.NavigateToNode(path, 0))
        return nullptr;
    auto* part = xr_new<CUIStatic>(path);
    part->SetAutoDelete(true);
    CUIXmlInitBase::InitStatic(xml, path, 0, part);
    board.AttachChild(part);
    return part;
}
} // namespace

struct CUIPadKeyboard::Board
{
    // What the letters were last written for.
    struct Letters
    {
        int row{-1}, column{};
        bool capital{}, russian{};
        bool operator==(const Letters&) const = default;
    };

    CUIWindow window{"CUIPadKeyboard"};
    CUIStatic *field{}, *caret{}, *chosen{}, *alphabet{}, *shift{}, *shift_lit{};
    std::array<std::array<CUIStatic*, Columns>, Rows> keys{};
    float below{}, above{}; // the text that is written stands above the keyboard, or under it

    Letters letters;
    const CUICustomEdit* edit{};
    xr_string text;
    const u32 look{UICanvas::Look()};

    Board();
};

CUIPadKeyboard::Board::Board()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_pad_keyboard.xml", false) ||
        !xml.NavigateToNode("board", 0))
        return;

    CUIXmlInitBase::InitWindow(xml, "board", 0, &window);
    below = window.GetWndPos().y;
    above = xml.ReadAttribFlt("board", 0, "above", below);
    field = add_part(xml, "board:field", window);
    caret = add_part(xml, "board:caret", window);
    const Fvector2 step{xml.ReadAttribFlt("board:key", 0, "step_x"), xml.ReadAttribFlt("board:key", 0, "step_y")};
    for (int row = 0; row < Rows; ++row)
    {
        for (int column = 0; column < Columns; ++column)
        {
            CUIStatic* key = keys[row][column] = add_part(xml, "board:key", window);
            if (key)
                key->SetWndPos({key->GetWndPos().x + step.x * column, key->GetWndPos().y + step.y * row});
        }
    }
    chosen = add_part(xml, "board:chosen", window);
    shift = add_part(xml, "board:shift", window);
    shift_lit = add_part(xml, "board:shift_lit", window);
    alphabet = add_part(xml, "board:alphabet", window);
    for (const pcstr path : {"board:space", "board:erase", "board:done"})
        add_part(xml, path, window);

    constexpr std::pair<pcstr, EGameActions> signs[] = {{"board:pad_shift", kUI_TAB_PREV},
        {"board:pad_alphabet", kUI_TAB_NEXT}, {"board:pad_space", kUI_ACTION_2}, {"board:pad_erase", kUI_ACTION_1},
        {"board:pad_done", kQUIT}};
    for (const auto& [path, action] : signs)
    {
        if (!xml.NavigateToNode(path, 0))
            continue;
        auto* sign = xr_new<CUIPadSign>(action);
        sign->SetAutoDelete(true);
        CUIXmlInitBase::InitWindow(xml, path, 0, sign);
        window.AttachChild(sign);
    }
}

CUIPadKeyboard::CUIPadKeyboard() = default;
CUIPadKeyboard::~CUIPadKeyboard() = default;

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
    m_held = key;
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
    if (key != m_held || Device.ContinualSeconds() < m_next_repeat ||
        (action != kUI_ACTION_1 && action != kUI_ACCEPT && action != kUI_ACTION_2))
        return;
    Press(window, key);
    m_next_repeat = Device.ContinualSeconds() + 0.07f;
}

// The end of the line that is being written, as much of it as has room.
void CUIPadKeyboard::ShowText(CUICustomEdit& edit)
{
    Board& board = *m_board;
    if (!board.field || (board.edit == &edit && board.text == edit.GetText()))
        return;
    board.edit = &edit;
    board.text = edit.GetText();

    xr_string words = board.text;
    if (const size_t line = words.rfind('\n'); line != xr_string::npos)
        words.erase(0, line + 1);
    // More never has room, and the rest of a long text is not measured.
    if (constexpr size_t most = 160; words.size() > most)
        words.erase(0, words.size() - most);
    if (edit.TextItemControl()->IsPasswordMode())
        words.assign(words.size(), '*');

    const float indent = board.field->TextItemControl()->GetTextOffset().x;
    const auto width = [font = board.field->GetFont()](pcstr line)
    {
        float taken = font->SizeOf_(line);
        UI().ClientToScreenScaledWidth(taken);
        return taken;
    };
    size_t from = 0;
    while (from < words.size() && width(words.c_str() + from) > board.field->GetWidth() - 2.f * indent)
        ++from;
    board.field->SetText(words.c_str() + from);
    if (board.caret)
    {
        const float end = board.field->GetWndPos().x + indent + width(words.c_str() + from);
        board.caret->SetWndPos({end + board.caret->GetWidth(), board.caret->GetWndPos().y});
    }
}

void CUIPadKeyboard::ShowLetters()
{
    Board& board = *m_board;
    const Board::Letters now{m_row, m_column, m_capital, Russian()};
    if (board.letters == now)
        return;
    const Board::Letters& was = board.letters;
    const bool others = was.row < 0 || was.capital != now.capital || was.russian != now.russian;
    board.letters = now;

    const auto put = [](CUIStatic* key, char32_t letter)
    {
        const char words[] = {typed(letter), '\0'};
        if (key)
            key->SetText(words);
    };
    put(board.chosen, Letter(m_row, m_column));
    if (const CUIStatic* under = board.keys[m_row][m_column]; under && board.chosen)
        board.chosen->SetWndPos(under->GetWndPos());
    if (!others)
        return;

    for (int row = 0; row < Rows; ++row)
    {
        for (int column = 0; column < Columns; ++column)
            put(board.keys[row][column], Letter(row, column));
    }
    if (board.shift)
        board.shift->Show(!m_capital);
    if (board.shift_lit)
        board.shift_lit->Show(m_capital);
    // The key says what it gives.
    if (board.alphabet)
        board.alphabet->SetTextST(now.russian ? "st_pad_latin" : "st_pad_cyrillic");
}

void CUIPadKeyboard::Draw()
{
    if (!m_board || m_board->look != UICanvas::Look())
        m_board = std::make_unique<Board>();

    CUICustomEdit& edit = *CUICustomEdit::Focused();
    ShowText(edit);
    ShowLetters();

    Frect written;
    edit.GetAbsoluteRect(written);
    CUIWindow& window = m_board->window;
    const bool low = written.lt.y + written.rb.y > UI_BASE_HEIGHT;
    window.SetWndPos({window.GetWndPos().x, low ? m_board->above : m_board->below});
    window.SetScale(UICore::SpaceOf(window.GetWndRect()));
    m_surface.Show(window);
}
