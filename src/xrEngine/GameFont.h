#pragma once

#include "Include/xrAPI/IGameFont.hpp"
#include "xrLocalization/TextSigns.h"
#include "xrEngine/Text/FontFaces.h"
#include "xrCore/Text/CodePage.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"
#include "Include/xrRender/FactoryPtr.h"

#include <span>

class IUIShader;

// A text laid out by a font: what CGameFont::Draw puts on the screen again and again without reading the text.
class CTextRun
{
    friend class CGameFont;

    struct Glyph
    {
        float x; // from the start of the text, in pixels
        u16 code;
    };
    xr_vector<Glyph> m_glyphs;
    float m_width{};
    u32 m_stamp{}; // CGameFont::m_stamp of the time; 0: to be laid out

public:
    // In pixels.
    float Width() const { return m_width; }
    void Reset() { m_stamp = 0; }
};

class CGameFont final : public IGameFont
{
    // A text waiting for OnRender.
    struct Line
    {
        u32 first, count; // in m_queued
        float width;
        float x, y;
        float height;
        u32 color;
        EAligment align;
    };

    EAligment eCurrentAlignment;
    u8 uFlags;
    u32 dwCurrentColor;
    float fCurrentHeight;
    float fCurrentX, fCurrentY;
    Fvector2 vInterval;
    float fHeight;
    float fXStep;

    xr_vector<Fvector> m_characters; // where each lies in the texture, in texels, and its width in pixels of the screen
    float m_scale{1.f};              // pixels of the screen to a texel
    FactoryPtr<IUIShader> m_shader;
    Fvector2 m_atlas{}; // the size of the texture; 0: not known yet
    // The outlines the letters are drawn from; without a face the texture is drawn. The faces outlive it.
    std::shared_ptr<FontFaces> m_faces;
    SizedFace m_face;
    CodePage m_page{CodePage::Cyrillic}; // of the language's texts
    bool m_unicode{}; // the font is the face alone: codes are characters of Unicode, m_characters is empty

    u32 m_stamp{}; // of the state texts are laid out in, one of its own for every font and state

    xr_vector<Line> m_lines;
    xr_vector<CTextRun::Glyph> m_queued;

    static inline u32 s_waiting{}; // lines of all fonts
    static inline u32 s_missed{};

    void Restamp();
    bool KnowsAtlas();
    TextSigns Signs(std::string_view text) const { return {text, IsMultibyte() || m_unicode, m_page}; }
    // The code this font has for a character of the text.
    u16 CodeOf(const TextSigns& signs, u16 code) const
    {
        return m_unicode && !signs.Utf8() ? u16(CharacterOf(u8(code), m_page)) : code;
    }
    // The room of a character, in pixels.
    float Cell(u16 code) const
    {
        return m_unicode ? m_faces->Advance(*m_face.face, char16_t(code)) * m_face.size : m_characters[code].z;
    }
    float Advance(u16 code) const;
    float Width(const TextSign& sign) const;
    // Appends the glyphs of the text; returns its width. `keys` is set when the text names the key of an action.
    float Place(std::string_view text, xr_vector<CTextRun::Glyph>& glyphs, bool& keys) const;
    void Imprint(std::span<const CTextRun::Glyph> glyphs, const Line& line) const;
    void ImprintLetters(std::span<const CTextRun::Glyph> glyphs, float left, float top, float stretch, u32 high, u32 low) const;

public:
    CGameFont(pcstr section, u8 flags = 0);
    CGameFont(pcstr shader, pcstr texture, u8 flags = 0, float em = 0.f);
    ~CGameFont() override { Clear(); }

    void Initialize(pcstr shader, pcstr texture) override { Initialize(shader, texture, 0.f); }
    // `em`: the size of the letters in pixels; nought: the share of the screen the texture has on one of 1080 lines.
    void Initialize(pcstr shader, pcstr texture, float em);
    // Draws with gamedata\fonts\<face>.ttf until the next Initialize, an em of so many pixels; nought: lines as high as
    // the texture's. The texture stays where the font cannot be read.
    void UseFace(pcstr face, float size);
    // The size of the letters in pixels: an em of the face, the line of a texture's.
    float Em() const { return m_face ? m_face.size : fCurrentHeight; }
    // Once a frame before anything is drawn: the letters that are ready go into the atlas.
    static void Begin();
    // Whether a line of any font waits for OnRender.
    static bool Waiting() { return s_waiting != 0; }
    // How many letters were left out so far, since their pictures are being made or the atlas is not read yet: a text drawn
    // while the number grew is not whole.
    static u32 Missed() { return s_missed; }
    // FontFaces::Finish of its letters.
    bool FinishLetters() const { return m_faces && m_faces->Finish(); }
    void SetColor(u32 C) override { dwCurrentColor = C; }
    u32 GetColor() const override { return dwCurrentColor; }
    void SetHeightI(float S) override;
    void SetHeight(float S) override;
    float GetHeight() const override { return fCurrentHeight; };
    void SetInterval(float x, float y) override;
    void SetInterval(const Fvector2& v) override { SetInterval(v.x, v.y); };
    void SetAligment(EAligment aligment) override { eCurrentAlignment = aligment; }
    float SizeOf_(pcstr s) override;
    float CurrentHeight_() override;
    void OutSetI(float x, float y) override;
    void OutSet(float x, float y) override;
    Fvector2 GetPosition() const override { return {fCurrentX, fCurrentY}; }
    void MasterOut(bool bCheckDevice, bool bUseCoords, bool bScaleCoords, bool bUseSkip, float _x, float _y,
        float _skip, pcstr fmt, va_list p) override;
    bool IsMultibyte() const override { return (uFlags & fsMultibyte); };
    void OutI(float _x, float _y, pcstr fmt, ...) override;
    void Out(float _x, float _y, pcstr fmt, ...) override;
    void OutNext(pcstr fmt, ...) override;
    void OutNextVA(pcstr format, va_list args) override;
    void OutSkip(float val = 1.f) override;
    void OnRender() override;
    void Clear() override;

    // Whether the run is the text it was laid out from: the font and its interval have not changed since. A text that
    // names the key of an action is laid out for every drawing, since the key may change.
    bool Current(const CTextRun& run) const { return run.m_stamp == m_stamp; }
    void Layout(CTextRun& run, std::string_view text) const;
    // Draws at once, over the texts that wait for OnRender, in the current colour, height and alignment.
    void Draw(const CTextRun& run, float x, float y);

    // Calls `take` for every sign of the text with the sign and its width in pixels, until it returns false.
    template <class Take>
    void ForEachSign(std::string_view text, Take&& take) const
    {
        TextSign sign;
        for (TextSigns signs = Signs(text); signs.Next(sign);)
        {
            if (!sign.action)
                sign.code = CodeOf(signs, sign.code);
            if (!take(sign, Width(sign)))
                break;
        }
    }
    // How many bytes from the start of the text fit into the width.
    u32 CutToWidth(float width, std::string_view text) const;
};
