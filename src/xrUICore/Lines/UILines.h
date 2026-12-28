// File:		UILines.h
// Description:	Multilines Text Control
// Created:		11.03.2005
// Author:		Serge Vynnycheko
// Mail:		narrator@gsc-game.kiev.ua
//
// Copyright 2005 GSC Game World

#pragma once

#include "xrUICore/Lines/UILine.h"
#include "xrUICore/uiabstract.h"

class CUIWindow;

class CUILines final : public CDeviceResetNotifier
{
    friend class CUICustomEdit;

public:
    CUILines();

    // The window that shows the text: it is stale when the text changes.
    void SetOwner(CUIWindow* owner) { m_owner = owner; }

    void SetText(LPCSTR text);
    void SetTextST(LPCSTR text);
    LPCSTR GetText() const;
    //--
    void SetTextColor(u32 color);
    u32 GetTextColor() { return m_dwTextColor; }
    void SetFont(CGameFont* pFont);
    CGameFont* GetFont() { return m_pFont; }
    void SetTextAlignment(ETextAlignment al)
    {
        if (std::exchange(m_eTextAlign, al) == al)
            return;
        uFlags.set(flNeedReparse, true);
        Changed();
    }
    ETextAlignment GetTextAlignment() { return m_eTextAlign; }
    void SetVTextAlignment(EVTextAlignment al)
    {
        if (std::exchange(m_eVTextAlign, al) != al)
            Changed();
    }
    EVTextAlignment GetVTextAlignment() { return m_eVTextAlign; }
    void SetTextComplexMode(bool mode = true);
    void SetPasswordMode(bool mode = true);
    bool IsPasswordMode() { return !!uFlags.test(flPasswordMode); }
    void SetColoringMode(bool mode);
    void SetCutWordsMode(bool mode);
    void SetUseNewLineMode(bool mode);
    void SetEllipsis(bool mode);

    void Draw(float x, float y);

    // CDeviceResetNotifier methods
    void OnDeviceReset() override;

    // own methods
    void Reset();
    void ParseText(bool force = false);
    float GetVisibleHeight();
    // From a line to the next, in units of the interface; 0: as the font has it. The letters stand in the middle of a line.
    void SetLineHeight(float height)
    {
        if (std::exchange(m_line_height, height) != height)
            Changed();
    }
    // Of the widest line.
    float GetVisibleWidth();
    // What does not fit is left out in its own way.
    [[nodiscard]] bool Cuts() const { return uFlags.test(flEllipsis); }
    // The text as ParseText broke it.
    const xr_vector<CUILine>& Lines() const { return m_lines; }
    float GetIndentByAlign() const;

    const Fvector2& GetTextOffset() const { return m_TextOffset; }
    void SetTextOffset(const Fvector2& offset)
    {
        if (m_TextOffset.x == offset.x && m_TextOffset.y == offset.y)
            return;
        m_TextOffset = offset;
        Changed();
    }

    Fvector2 m_wndSize{};
    Fvector2 m_wndPos{};

protected:
    void Changed();
    void SetFlag(u8 flag, bool on);
    // %c[255,255,255,255]
    // Nothing: the text's own.
    std::optional<u32> GetColorFromText(const xr_string& str) const;
    float GetVIndentByAlign();
    float FontLineHeight() const;
    float LineHeight() const { return m_line_height > 0.f ? m_line_height : FontLineHeight(); }
    CUISubLine CutFirstColoredTextEntry(xr_string& text) const;
    CUILine ParseTextToColoredLine(const std::string_view& str) const;
    void BreakByWords(CUILine& line);
    void BreakByCharacters(CUILine& line, bool new_lines);
    // How many pixels of the font fit into the width of the window.
    float RoomInPixels() const;
    const CTextRun& SimpleRun();

protected:
    enum : u8
    {
        flNeedReparse = (1 << 0),
        flComplexMode = (1 << 1),
        flPasswordMode = (1 << 2),
        flColoringMode = (1 << 3),
        flCutWordsMode = (1 << 4),
        flRecognizeNewLine = (1 << 5),
        flEllipsis = (1 << 6),
        flNeedRefit = (1 << 7) // to be parsed again if the width is another one than it was parsed for
    };

    CUIWindow* m_owner{};
    Fvector2 m_TextOffset{};
    Flags8 uFlags{};
    ETextAlignment m_eTextAlign{ CGameFont::alLeft };
    EVTextAlignment m_eVTextAlign{ valTop };
    u32 m_dwTextColor{ 0xffffffff };

    xr_vector<CUILine> m_lines; // parsed text
    float m_parsed_width{};
    float m_line_height{};
    CTextRun m_run; // what the simple mode draws
    float m_run_room{};
    shared_str m_text{ "" };
    CGameFont* m_pFont{};
};
