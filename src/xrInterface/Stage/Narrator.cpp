// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Narrator.h"

#include "xrCore/Text/CodePage.h"
#include "xrEngine/Accessibility.h"
#include "xrInterface/Model/Hud.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Menu/UIOptionRow.h"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrUICore/MessageBox/UIMessageBox.h"
#include "xrUICore/ui_focus.h"

namespace
{
using Mode = AccessibilityOptions::Narrator;

// Words without the marks of colour and the ends of lines.
xr_string plain(const xr_string& text)
{
    xr_string words;
    words.reserve(text.size());
    for (size_t at = 0; at < text.size(); ++at)
    {
        if (text.compare(at, 3, "%c[") == 0)
        {
            const size_t end = text.find(']', at);
            if (end == xr_string::npos)
                break;
            at = end;
            continue;
        }
        const char sign = text[at];
        // The sources of texts write a new line as two signs.
        const bool line = sign == '\\' && at + 1 < text.size() && text[at + 1] == 'n';
        if (line)
            ++at;
        words += line || sign == '\n' || sign == '\r' || sign == '\t' ? ' ' : sign;
    }
    const size_t from = words.find_first_not_of(' ');
    return from == xr_string::npos ? xr_string{} : words.substr(from, words.find_last_not_of(' ') - from + 1);
}

void join(xr_string& all, const xr_string& more)
{
    if (more.empty())
        return;
    if (!all.empty())
        all += ", ";
    all += more;
}

// What is written on the pieces of a window, in their order; `but` is told already.
void gather(const CUIWindow& window, const CUIWindow* but, xr_string& words, u32& left)
{
    for (const CUIWindow* child : window.GetChildWndList())
    {
        if (!left)
            return;
        if (child == but || !child->IsShown())
            continue;
        if (const xr_string own = plain(child->Spoken()); !own.empty())
        {
            join(words, own);
            --left;
        }
        gather(*child, but, words, left);
    }
}

const CUIOptionRow* row_of(const CUIWindow& control)
{
    for (const CUIWindow* window = &control; window; window = window->GetParent())
    {
        if (const auto* const row = smart_cast<const CUIOptionRow*>(window))
            return row;
    }
    return nullptr;
}

constexpr u32 k_pieces = 6;

void read(const CUIWindow& control, xr_string& name, xr_string& value)
{
    name = plain(control.Spoken());
    value = plain(control.SpokenValue());
    u32 left = k_pieces;
    if (const CUIOptionRow* const row = row_of(control); row && row->Caption())
    {
        const xr_string own = name;
        name = plain(row->Caption()->Spoken());
        if (value.empty())
            value = own;
        // The value may stand beside the control.
        if (value.empty())
            gather(*row, row->Caption(), value, left);
    }
    else if (name.empty())
        gather(control, nullptr, name, left);
}

pcstr letters_of(const shared_str& language)
{
    static constexpr std::pair<pcstr, pcstr> known[] = {{"rus", "ru"}, {"ukr", "uk"}, {"pol", "pl"}, {"ger", "de"}, {"deu", "de"},
        {"fra", "fr"}, {"spa", "es"}, {"ita", "it"}};
    const auto* const it = std::ranges::find_if(known, [&](const auto& pair) { return language == pair.first; });
    return it != std::end(known) ? it->second : "en";
}

CodePage page_of_texts()
{
    const shared_str prefix = StringTable().GetCurrentFontPrefix();
    return prefix == "_west" ? CodePage::Western : prefix == "_cent" ? CodePage::CentralEuropean : CodePage::Cyrillic;
}
} // namespace

namespace ui
{
Narrator& narrator()
{
    static Narrator one;
    return one;
}

bool Narrator::Reads() { return g_accessibility.narrator != u32(Mode::Off); }

void Narrator::Rest()
{
    m_speech.reset();
    m_language = shared_str{};
    m_top = m_control = nullptr;
    m_tip = shared_str{};
}

void Narrator::Say(const xr_string& text, const bool at_once)
{
    if (text.empty())
        return;
    static const bool written = strstr(Core.Params, "-log_narrator");
    if (written)
        Msg("* narrator: %s", text.c_str());
    if (!m_speech)
        m_speech = std::make_unique<Platform::Speech>();
    if (!*m_speech)
        return;
    if (const shared_str language = StringTable().GetCurrentLanguage(); language != m_language)
    {
        m_language = language;
        m_speech->language(letters_of(language));
    }
    m_speech->speed(g_accessibility.narrator_speed);
    m_speech->volume(g_accessibility.narrator_volume);
    m_speech->say(PageToUtf8(text, page_of_texts()).c_str(), at_once);
}

void Narrator::Follow(const CUIDialogWnd* top)
{
    if (!Reads())
    {
        if (m_speech)
            Rest();
        return;
    }

    bool asked = false;
    if (top != m_top)
    {
        // What the closed window was saying is over.
        if (m_speech && !top)
            m_speech->hush();
        m_top = top;
        m_control = nullptr;
        if (const auto* const question = smart_cast<const CUIMessageBoxEx*>(top); question && question->m_pMessageBox)
        {
            Say(plain(question->m_pMessageBox->GetText()), true);
            asked = true;
        }
    }

    if (!top)
    {
        // What the key of use would do.
        const shared_str& tip = hud().tip->text;
        if (g_accessibility.narrator == u32(Mode::MenusAndMessages) && tip != m_tip)
            Say(plain(tip.size() ? tip.c_str() : ""), true);
        m_tip = tip;
        return;
    }

    const CUIFocusSystem& focus = UI().Focus();
    const CUIWindow* const control = focus.Stepping() ? focus.GetFocused() : focus.Hovered();
    if (!control)
    {
        m_control = nullptr;
        return;
    }
    xr_string name, value;
    read(*control, name, value);
    if (control != m_control || name != m_name)
    {
        xr_string words = name;
        join(words, value);
        Say(words, !asked);
    }
    else if (value != m_value)
        Say(value, true);
    m_control = control;
    m_name = std::move(name);
    m_value = std::move(value);
}

void Narrator::Tell(const pcstr caption, const pcstr text)
{
    if (g_accessibility.narrator != u32(Mode::MenusAndMessages))
        return;
    xr_string words = plain(caption ? caption : "");
    join(words, plain(text ? text : ""));
    Say(words, false);
}
} // namespace ui
