// File:		UILines.cpp
// Description:	Multi-line Text Control
// Created:		12.03.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#include "pch.hpp"
#include "UILines.h"
#include "Windows/UIWindow.h"
#include "XML/UIXmlInitBase.h"
#include "xrCore/Tuning.h"

namespace
{
struct TextLines
{
    shared_str cut;

    void Read(const Tuning::Section& in) { in(cut, "cut"); }
};
const Tuning::Table<TextLines> g_text_lines{"engine_text_lines"};
} // namespace

constexpr auto COLOR_TAG_BEGIN = "%c[";
constexpr auto COLOR_TAG_END = ']';

CUILines::CUILines()
{
    uFlags.set(flNeedReparse, false);
    uFlags.set(flComplexMode, false);
    uFlags.set(flPasswordMode, false);
    uFlags.set(flColoringMode, true);
    uFlags.set(flCutWordsMode, false);
    uFlags.set(flRecognizeNewLine, true);
}

void CUILines::Changed()
{
    if (m_owner)
        m_owner->Stale();
}

void CUILines::SetFlag(u8 flag, bool on)
{
    if (!!uFlags.test(flag) == on)
        return;
    uFlags.set(flag, on);
    m_run.Reset();
    Changed();
}

void CUILines::SetTextComplexMode(bool mode)
{
    SetFlag(flComplexMode, mode);
    if (mode)
        SetFlag(flPasswordMode, false);
}

void CUILines::SetPasswordMode(bool mode)
{
    SetFlag(flPasswordMode, mode);
    if (mode)
        SetFlag(flComplexMode, false);
}

void CUILines::SetColoringMode(bool mode) { SetFlag(flColoringMode, mode); }
void CUILines::SetCutWordsMode(bool mode) { SetFlag(flCutWordsMode, mode); }
void CUILines::SetEllipsis(bool mode) { SetFlag(flEllipsis, mode); }
void CUILines::SetUseNewLineMode(bool mode) { SetFlag(flRecognizeNewLine, mode); }
void CUILines::SetText(const char* text)
{
    if (!m_pFont)
        m_pFont = UI().Font().Usual();

    if (text && text[0] != 0)
    {
        if (m_text == text)
            return;
        m_text = text;
        m_run.Reset();
        uFlags.set(flNeedReparse, true);
        Changed();
    }
    else if (!m_text.empty())
    {
        m_text = "";
        Reset();
        Changed();
    }
}
void CUILines::SetTextST(LPCSTR str_id) { SetText(StringTable().translate(str_id).c_str()); }
LPCSTR CUILines::GetText() const { return m_text.c_str(); }
void CUILines::Reset() { m_lines.clear(); }

float CUILines::RoomInPixels() const
{
    float pixel = 1.f;
    UI().ClientToScreenScaledWidth(pixel);
    return m_wndSize.x / pixel;
}

void CUILines::ParseText(bool force)
{
    if (!m_pFont)
        return;
    if (!force)
    {
        if (!uFlags.test(flComplexMode))
            return;
        const bool refit = uFlags.test(flNeedRefit) && m_wndSize.x != m_parsed_width;
        uFlags.set(flNeedRefit, false);
        if (!refit && !uFlags.test(flNeedReparse))
            return;
    }

    Reset();
    m_parsed_width = m_wndSize.x;
    uFlags.set(flNeedReparse | flNeedRefit, false);

    CUILine line;
    if (uFlags.test(flColoringMode))
        line = ParseTextToColoredLine(m_text.c_str());
    else
        line.AddSubLine({ m_text.c_str() });

    const bool new_lines = uFlags.test(flRecognizeNewLine) && line.ProcessNewLines(m_pFont->IsMultibyte());

    if (m_pFont->IsMultibyte())
        BreakByCharacters(line, new_lines);
    else
        BreakByWords(line);
}

void CUILines::BreakByCharacters(CUILine& line, bool new_lines)
{
    // A line of several colours is drawn as it is.
    if (line.m_subLines.size() > 1 && !new_lines)
    {
        m_lines.emplace_back(std::move(line));
        return;
    }

    const float room = RoomInPixels();
    CUILine broken;
    for (const CUISubLine& subline : line.m_subLines)
    {
        const std::string_view text = subline.m_text;
        const auto add = [&](u32 from, u32 to, bool ends)
        {
            broken.AddSubLine({ xr_string(text.substr(from, to - from)), subline.m_color });
            if (ends)
            {
                m_lines.emplace_back(std::move(broken));
                broken.Clear();
            }
        };

        u32 from = 0;
        float taken = 0.f;
        TextSign before{};
        m_pFont->ForEachSign(text, [&](const TextSign& sign, float width)
        {
            const auto is = [](const TextSign& s, bool (*kind)(u16)) { return !s.action && kind(s.code); };
            if (taken + width > room && sign.begin > 0 && sign.end < text.size() && !is(sign, IsBadStartCharacter) &&
                !is(before, IsBadEndCharacter))
            {
                add(from, sign.begin, true);
                from = sign.begin;
                taken = 0.f;
            }
            taken += width;
            before = sign;
            return true;
        });
        add(from, u32(text.size()), subline.m_last_in_line || &subline == &line.m_subLines.back());
    }
}

void CUILines::BreakByWords(CUILine& line)
{
    struct Sign
    {
        u32 begin, end;
        float width; // of the interface
        u16 code;
        bool space;
        bool ideograph;
    };
    static xr_vector<Sign> signs;

    const auto width_of = [](float pixels)
    {
        UI().ClientToScreenScaledWidth(pixels);
        return pixels;
    };

    const float max_width = m_wndSize.x;
    const float eps = width_of(m_pFont->SizeOf_("o")); // the room a line keeps free at its end
    float curr_width = 0.0f;
    CUILine broken;
    for (const CUISubLine& subline : line.m_subLines)
    {
        signs.clear();
        m_pFont->ForEachSign(subline.m_text, [&](const TextSign& sign, float width)
        {
            signs.push_back({ sign.begin, sign.end, width_of(width), sign.code,
                !sign.action && sign.code < 0x100 && isspace(sign.code), !sign.action && sign.code >= 0x2E80 });
            return true;
        });

        size_t from = 0, last_break = 0;
        for (size_t idx = 0; idx < signs.size(); ++idx)
        {
            const bool last = idx + 1 == signs.size();
            if (signs[idx].space)
                last_break = idx;
            // Ideographs are written without spaces: a line may end at any of them.
            else if (idx > from && (signs[idx].ideograph || signs[idx - 1].ideograph) &&
                !IsBadStartCharacter(signs[idx].code) && !IsBadEndCharacter(signs[idx - 1].code))
                last_break = idx - 1;

            const float width = signs[idx].width;
            const bool over = curr_width + width + eps > max_width;
            if (over || last)
            {
                if (last_break && !last)
                {
                    idx = last_break;
                    last_break = 0;
                }
                const u32 begin = signs[from].begin;
                // the space a line ends at would push a centred or right-aligned one off its place
                const bool hanging = over && signs[idx].space && m_eTextAlign != CGameFont::alLeft;
                const u32 end = hanging ? signs[idx].begin : signs[idx].end;
                broken.AddSubLine({ subline.m_text.substr(begin, end - begin), subline.m_color });
                from = idx + 1;
            }
            else
                curr_width += width;

            if (over || (last && subline.m_last_in_line))
            {
                m_lines.emplace_back(std::move(broken));
                broken.Clear();
                curr_width = 0.0f;
            }
        }
    }
    if (!broken.IsEmpty())
        m_lines.emplace_back(std::move(broken));
}

float CUILines::FontLineHeight() const
{
    float height = m_pFont->CurrentHeight_();
    UI().ClientToScreenScaledHeight(height);
    return height;
}

float CUILines::GetVisibleHeight()
{
    if (uFlags.test(flComplexMode))
    {
        ParseText();
        return LineHeight() * float(m_lines.size());
    }
    else
    {
        float _curr_h = m_pFont->GetHeight();
        UI().ClientToScreenScaledHeight(_curr_h);
        return _curr_h;
    }
}

float CUILines::GetVisibleWidth()
{
    float widest = 0.f;
    if (uFlags.test(flComplexMode))
    {
        ParseText();
        for (const CUILine& line : m_lines)
        {
            float width = 0.f;
            for (const CUISubLine& part : line.m_subLines)
                width += part.Width(m_pFont);
            widest = std::max(widest, width);
        }
    }
    else
        widest = SimpleRun().Width();
    UI().ClientToScreenScaledWidth(widest);
    return widest;
}

void CUILines::SetTextColor(u32 color)
{
    if (color == m_dwTextColor)
        return;
    uFlags.set(flNeedRefit, true);
    m_dwTextColor = color;
    Changed();
}

void CUILines::SetFont(CGameFont* pFont)
{
    if (pFont == m_pFont)
        return;
    uFlags.set(flNeedReparse, true);
    m_pFont = pFont;
    Changed();
}

const CTextRun& CUILines::SimpleRun()
{
    const bool ellipsis = !uFlags.test(flPasswordMode) && uFlags.test(flEllipsis);
    const float room = ellipsis ? RoomInPixels() : 0.f;
    if (m_pFont->Current(m_run) && (!ellipsis || room == m_run_room))
        return m_run;

    m_run_room = room;
    const std::string_view text{ m_text.c_str(), m_text.size() };
    if (uFlags.test(flPasswordMode))
        m_pFont->Layout(m_run, xr_string(CharacterCount(text), '*'));
    else
    {
        m_pFont->Layout(m_run, text);
        if (ellipsis && m_run.Width() > room + 1.f)
        {
            xr_string cut{ text.substr(0, m_pFont->CutToWidth(room - m_pFont->SizeOf_(g_text_lines->cut.c_str()), text)) };
            cut += g_text_lines->cut.c_str();
            m_pFont->Layout(m_run, cut);
        }
    }
    return m_run;
}

void CUILines::Draw(float x, float y)
{
    x += m_TextOffset.x;
    y += m_TextOffset.y;

    if (m_text.empty())
        return;

    R_ASSERT(m_pFont);
    m_pFont->SetColor(m_dwTextColor);
    m_pFont->SetAligment((CGameFont::EAligment)m_eTextAlign);

    if (!uFlags.is(flComplexMode))
    {
        Fvector2 text_pos;
        text_pos.x = x + GetIndentByAlign();
        text_pos.y = y + GetVIndentByAlign();
        UI().ClientToScreenScaled(text_pos);
        m_pFont->Draw(SimpleRun(), text_pos.x, text_pos.y);
    }
    else
    {
        ParseText();

        Fvector2 pos;
        // get vertical indent
        const float height = LineHeight();
        pos.y = y + GetVIndentByAlign() + (height - FontLineHeight()) * 0.5f;

        for (const auto& line : m_lines)
        {
            pos.x = x + GetIndentByAlign();
            line.Draw(m_pFont, pos.x, pos.y, m_dwTextColor);
            pos.y += height;
        }
    }
}

void CUILines::OnDeviceReset() { uFlags.set(flNeedReparse, true); }
float CUILines::GetIndentByAlign() const
{
    switch (m_eTextAlign)
    {
    case CGameFont::alCenter: { return (m_wndSize.x) / 2;
    }
    break;
    case CGameFont::alLeft: { return 0;
    }
    break;
    case CGameFont::alRight: { return (m_wndSize.x);
    }
    break;
    default: NODEFAULT;
    }
}

float CUILines::GetVIndentByAlign()
{
    switch (m_eVTextAlign)
    {
    case valTop: return 0;
    case valCenter: return (m_wndSize.y - GetVisibleHeight()) / 2;
    case valBottom: return m_wndSize.y - GetVisibleHeight();
    default: NODEFAULT;
    }
}

// %c[255,255,255,255]
// %c[default]
// %c[color_name]
std::optional<u32> CUILines::GetColorFromText(const xr_string& str) const
{
    auto begin = str.find(COLOR_TAG_BEGIN);
    const auto end = str.find(COLOR_TAG_END, begin);

    // Check if there even is a valid color tag
    if (begin == xr_string::npos || end == xr_string::npos || end - begin < 3)
        return {};

    // Extract color tag value
    const xr_string color_tag = str.substr(begin + 3, end - begin - 3);

    // Try default color
    if (color_tag == "default")
        return {};

    // Try predefined XML colors
    const auto* color_defs = CUIXmlInitBase::GetColorDefs();
    if (color_defs->find(color_tag.c_str()) != color_defs->end())
        return color_defs->at(color_tag.c_str());

    // Try parse values separated by commas
    const auto comma1_pos = str.find(',', begin);
    const auto comma2_pos = str.find(',', comma1_pos + 1);
    const auto comma3_pos = str.find(',', comma2_pos + 1);
    if (comma1_pos == xr_string::npos || comma2_pos == xr_string::npos || comma3_pos == xr_string::npos)
        return {};

    xr_string single_color;

    begin += 3;

    single_color = str.substr(begin, comma1_pos - 1);
    const u32 a = atoi(single_color.c_str());
    single_color = str.substr(comma1_pos + 1, comma2_pos - 1);
    const u32 r = atoi(single_color.c_str());
    single_color = str.substr(comma2_pos + 1, comma3_pos - 1);
    const u32 g = atoi(single_color.c_str());
    single_color = str.substr(comma3_pos + 1, end - 1);
    const u32 b = atoi(single_color.c_str());

    return color_argb(a, r, g, b);
}

CUILine CUILines::ParseTextToColoredLine(const std::string_view& str) const
{
    xr_string tmp{ str };

    CUILine line;
    do
    {
        line.AddSubLine(CutFirstColoredTextEntry(tmp));
    } while (!tmp.empty());

    return line;
}

CUISubLine CUILines::CutFirstColoredTextEntry(xr_string& text) const
{
    xr_string entry;
    std::optional<u32> color;

    auto begin = text.find(COLOR_TAG_BEGIN);
    auto end = text.find(COLOR_TAG_END, begin);
    if (xr_string::npos == end)
        begin = end;
    auto begin2 = text.find(COLOR_TAG_BEGIN, end);
    auto end2 = text.find(COLOR_TAG_END, begin2);
    if (xr_string::npos == end2)
        begin2 = end2;

    // if we do not have any color entry or it is single with 0 position
    if (xr_string::npos == begin)
    {
        entry = text;
        text.clear();
    }
    else if (0 == begin && xr_string::npos == begin2)
    {
        entry = text;
        color = GetColorFromText(entry);
        entry.replace(begin, end - begin + 1, "");
        text.clear();
    }
    // if we have color entry not at begin
    else if (0 != begin)
    {
        entry = text.substr(0, begin);
        text.replace(0, begin, "");
    }
    // if we have two color entries. and first has 0 position
    else if (0 == begin && xr_string::npos != begin2)
    {
        entry = text.substr(0, begin2);
        color = GetColorFromText(entry);
        entry.replace(begin, end - begin + 1, "");
        text.replace(0, begin2, "");
    }

    return { std::move(entry), color };
}
