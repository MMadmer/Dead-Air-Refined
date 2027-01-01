// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/UIPadKeyboard.h"

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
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
struct KeyboardData
{
    float repeat_first, repeat, push;
    u32 letters_most;

    void Read(const Tuning::Section& in)
    {
        in(repeat_first, "repeat_first");
        in(repeat, "repeat");
        in(push, "push", 0.f);
        in(letters_most, "letters_most");
    }
};
const Tuning::Table<KeyboardData> g_keyboard{"engine_window_keyboard"};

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
        size_t alphabet{};
        u32 revision{};
        bool capital{};
        bool operator==(const Letters&) const = default;
    };

    CUIWindow window{"CUIPadKeyboard"};
    CUIStatic *field{}, *caret{}, *chosen{}, *alphabet{}, *shift{}, *shift_lit{};
    CUIWindow* alphabet_sign{};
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
        if (action == kUI_TAB_NEXT)
            alphabet_sign = sign;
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

// The keyboards of the languages, the one in use first, each once and only when the page of the texts has its letters.
void CUIPadKeyboard::FindAlphabets()
{
    if (!m_alphabets.empty() && m_revision == StringTable().Revision())
        return;
    m_revision = StringTable().Revision();
    m_alphabet = 0;
    m_alphabets.clear();

    const auto written = [page = TextPage()](const char32_t letter)
    {
        char byte;
        return !letter || page == CodePage::Utf8 || ByteOf(letter, page, byte);
    };
    const auto add = [&](const bool only_written)
    {
        for (const xr_string& folder : Localization::order())
        {
            const Localization::Language language = Localization::language(folder);
            const auto& rows = language.keyboard.keys;
            if (language.keyboard == Localization::Keyboard{} ||
                std::ranges::contains(m_alphabets, language.keyboard, &Alphabet::keyboard) ||
                (only_written && !std::ranges::all_of(rows, [&](const auto& row) { return std::ranges::all_of(row, written); })))
                continue;
            xr_string name = language.code.substr(0, language.code.find('-'));
            std::ranges::transform(name, name.begin(), [](const char c) { return char(toupper(u8(c))); });
            m_alphabets.push_back({language.keyboard, std::move(name)});
        }
    };
    add(true);
    // Descriptions may give every language a keyboard of another page: one is needed all the same.
    if (m_alphabets.empty())
        add(false);
    Settle();
}

// The chosen place has a key.
void CUIPadKeyboard::Settle()
{
    const auto& keys = m_alphabets[m_alphabet].keyboard.keys;
    while (!keys[m_row][m_column])
    {
        m_column = (m_column + 1) % Columns;
        if (!m_column)
            m_row = (m_row + 1) % Rows;
    }
}

xr_string CUIPadKeyboard::Letter(int row, int column) const
{
    const char32_t c = m_alphabets[m_alphabet].keyboard.keys[row][column];
    if (!c)
        return {};
    return m_capital ? Capitalised(InPage(c)) : InPage(c);
}

void CUIPadKeyboard::Write(CUIDialogWnd& window) const
{
    window.OnTextInput(PageToUtf8(Letter(m_row, m_column)).c_str());
}

void CUIPadKeyboard::Move(const Fvector2& way)
{
    FindAlphabets();
    const float push = g_keyboard->push;
    // A place without a key is passed by.
    do
    {
        m_column = (m_column + (way.x > push) - (way.x < -push) + Columns) % Columns;
        m_row = (m_row + (way.y > push) - (way.y < -push) + Rows) % Rows;
    } while (!m_alphabets[m_alphabet].keyboard.keys[m_row][m_column]);
}

bool CUIPadKeyboard::Press(CUIDialogWnd& window, int key)
{
    FindAlphabets();
    m_held = key;
    m_next_repeat = Device.ContinualSeconds() + g_keyboard->repeat_first;
    switch (GetBindedAction(key, EKeyContext::UI))
    {
    case kUI_ACCEPT: Write(window); break;
    case kUI_ACTION_1:
        window.OnKeyboardAction(SDL_SCANCODE_BACKSPACE, WINDOW_KEY_PRESSED);
        window.OnKeyboardAction(SDL_SCANCODE_BACKSPACE, WINDOW_KEY_RELEASED);
        break;
    case kUI_ACTION_2: window.OnTextInput(" "); break;
    case kUI_TAB_PREV: m_capital = !m_capital; break;
    case kUI_TAB_NEXT:
        m_alphabet = (m_alphabet + 1) % m_alphabets.size();
        Settle();
        break;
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
    m_next_repeat = Device.ContinualSeconds() + g_keyboard->repeat;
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
    if (edit.TextItemControl()->IsPasswordMode())
        words.assign(CharacterCount(words), '*');
    size_t from = 0;
    // More never has room, and the rest of a long text is not measured.
    for (size_t left = CharacterCount(words); left > g_keyboard->letters_most; --left)
        from = CharacterAfter(words, from);

    const float indent = board.field->TextItemControl()->GetTextOffset().x;
    const auto width = [font = board.field->GetFont()](pcstr line)
    {
        float taken = font->SizeOf_(line);
        UI().ClientToScreenScaledWidth(taken);
        return taken;
    };
    while (from < words.size() && width(words.c_str() + from) > board.field->GetWidth() - 2.f * indent)
        from = CharacterAfter(words, from);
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
    const Board::Letters now{m_row, m_column, m_alphabet, m_revision, m_capital};
    if (board.letters == now)
        return;
    const Board::Letters& was = board.letters;
    const bool others = was.row < 0 || was.capital != now.capital || was.alphabet != now.alphabet || was.revision != now.revision;
    board.letters = now;

    const auto put = [](CUIStatic* key, const xr_string& letter)
    {
        if (key)
            key->SetText(letter.c_str());
    };
    put(board.chosen, Letter(m_row, m_column));
    if (const CUIStatic* under = board.keys[m_row][m_column]; under && board.chosen)
        board.chosen->SetWndPos(under->GetWndPos());
    if (!others)
        return;

    for (int row = 0; row < Rows; ++row)
    {
        for (int column = 0; column < Columns; ++column)
        {
            const xr_string letter = Letter(row, column);
            put(board.keys[row][column], letter);
            if (board.keys[row][column])
                board.keys[row][column]->Show(!letter.empty());
        }
    }
    if (board.shift)
        board.shift->Show(!m_capital);
    if (board.shift_lit)
        board.shift_lit->Show(m_capital);
    // The key says what it gives.
    const bool several = m_alphabets.size() > 1;
    if (board.alphabet)
    {
        board.alphabet->Show(several);
        board.alphabet->SetText(m_alphabets[(m_alphabet + 1) % m_alphabets.size()].name.c_str());
    }
    if (board.alphabet_sign)
        board.alphabet_sign->Show(several);
}

void CUIPadKeyboard::Draw()
{
    if (!m_board || m_board->look != UICanvas::Look())
        m_board = std::make_unique<Board>();

    FindAlphabets();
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
