// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Fonts as outlines (gamedata\fonts\<name>.ttf) and the pictures their letters are drawn from: a picture of distances is
// made once a letter, on a thread of its own, and serves every size (docs/dead-air/FONTS.md). A letter whose picture is
// not made yet is not drawn. Everything here is for the thread that draws the interface.
#pragma once

#include "DistanceField.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_unordered_map.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/UIShader.h"

#include <array>
#include <memory>

class FontFace;
class LetterBaker;

struct LetterWish
{
    FontFace* face;
    char16_t character;

    bool operator==(const LetterWish&) const = default;
};
struct DrawnLetter
{
    LetterWish wish;
    GlyphField field;
};

// Between the middles of the picture's outermost texels, so that a letter reads nothing of its neighbours.
struct LetterPicture
{
    float left, top, right, bottom; // in em from the pen: y up, zero on the line the letters stand on
    float u1, v1, u2, v2;           // the whole of u is the page, as xms_ui_text.ps reads it
    float advance;                  // in em
};

class FontFace
{
    friend class FontFaces;
    friend class LetterBaker;

    enum class State : u8
    {
        Unknown,
        Ahead, // asked for before a text needs it
        Missed,
        Empty,  // nothing to draw: a space
        Lacked, // the font has no such letter
        Drawn,
    };
    struct Letter
    {
        LetterPicture picture;
        State state;
        u8 page;
    };
    using Row = std::array<Letter, 0x100>;

    TrueTypeFont m_font;
    std::array<std::unique_ptr<Row>, 0x100> m_letters; // by the character's upper byte

    Letter& At(char16_t character);

public:
    bool Has(char16_t character) const { return m_font.GlyphOf(character) != 0; }
    // In em.
    float Advance(char16_t character) const { return m_font.Advance(m_font.GlyphOf(character)); }
    float Ascent() const { return m_font.Ascent(); }
    float Descent() const { return m_font.Descent(); }
};

// A face at a size.
struct SizedFace
{
    FontFace* face{};
    float size{};     // of the em, in pixels
    float baseline{}; // how far under the top of a line its letters stand

    explicit operator bool() const { return face != nullptr; }
};

class FontFaces
{
public:
    // One for all fonts, for as long as one of them holds it.
    static std::shared_ptr<FontFaces> Shared();

    FontFaces();
    ~FontFaces();
    FontFaces(const FontFaces&) = delete;
    FontFaces& operator=(const FontFaces&) = delete;

    // Null, and the log says why, for a font that cannot be read.
    FontFace* Open(pcstr name);
    // In the pixels of the picture, the outlines of the letters of a bitmap font (dead_air_x64_fonts.ltx); none where its picture is not the one they
    // were traced from. `texture`: under gamedata\textures, without an extension.
    SizedFace OfAtlas(pcstr texture);
    // The size of its em in texels, whatever the picture is now; nought for one that was not traced.
    float EmOfAtlas(pcstr texture) const;

    // The same whatever the picture is now, and for a texture that was not traced the common face in lines as high: for a
    // text whose letters no picture holds.
    SizedFace OfAnyAtlas(pcstr texture, float line);
    // The faces a letter is taken from when its own lacks it: this one, unless the name is empty, and the common one.
    void StandIn(pcstr font);
    // In em, of the face the letter is drawn with.
    float Advance(const FontFace& face, char16_t character) const
    {
        const FontFace* const other = m_others.empty() || face.Has(character) ? nullptr : Other(character);
        return (other ? *other : face).Advance(character);
    }

    // Null for a letter that has nothing to draw or is not drawn yet, `coming` then; one that is not drawn goes before all
    // asked ahead.
    const LetterPicture* Picture(FontFace& face, char16_t character, bool& coming)
    {
        const FontFace::Letter& letter = face.At(character);
        if (letter.state == FontFace::State::Drawn)
        {
            m_pages[letter.page].used = m_frame;
            return &letter.picture;
        }
        if (letter.state <= FontFace::State::Ahead)
            Miss(face, character);
        if (letter.state == FontFace::State::Lacked)
            if (FontFace* const other = Other(character))
                return Picture(*other, character, coming);
        coming = letter.state == FontFace::State::Missed;
        return nullptr;
    }
    // Asks for a letter before a text needs it.
    void Want(FontFace& face, char16_t character);
    // Puts what is drawn into the pages, and has what was asked for since drawn. `frame`: the number of this one.
    void Update(u32 frame);
    // The same, once a frame.
    void Begin(u32 frame)
    {
        if (frame != m_frame)
            Update(frame);
    }
    // How many times a page was filled anew: what was drawn before and is still shown reads other letters from it.
    static u32 Refilled() { return s_refilled; }
    // Draws every letter the texts so far lacked, before it returns: for a picture of a text that is made once and kept.
    // False when they lacked none and the picture is whole as it is.
    bool Finish();

    // What letters are drawn with, whatever page they lie on.
    IUIShader& Shader() { return *m_shader; }

    static constexpr u32 PageSide = 512;    // xms_ui_text.ps knows it
    static constexpr u32 PagesAtFirst = 8;  // a megabyte each; the letters of a language in all the game's faces take five
    static constexpr u32 PagesAtMost = 64;  // three thousand ideographs

private:
    struct Page
    {
        u32 shelf_top{}, shelf_height{}, shelf_end{};
        u32 used{}; // the last frame that drew a letter of it
        xr_vector<LetterWish> letters;
    };
    struct Traced
    {
        shared_str face;
        float size, baseline;
        u32 checksum;
    };

    static inline u32 s_refilled{};

    const Traced* TracedOf(pcstr texture) const;
    // The first of those that stand in that has the letter, or null.
    FontFace* Other(char16_t character) const;
    void Miss(FontFace& face, char16_t character);
    bool Place(const DrawnLetter& drawn);
    // Room for the letter on the page being filled, else on the next one. False when every page holds letters of this frame.
    bool MakeRoom(const GlyphField& field);
    bool NextPage();

    xr_unordered_map<xr_string, std::unique_ptr<FontFace>> m_faces;
    xr_unordered_map<xr_string, Traced> m_traced; // by the name of the atlas
    shared_str m_common;                          // the face with the most letters
    xr_vector<FontFace*> m_others;                // stand in, in this order
    FactoryPtr<IUIShader> m_shader;

    xr_vector<Page> m_pages;
    u32 m_layers{};  // pages the texture has room for
    u32 m_filling{}; // the page letters go to
    u32 m_frame{};
    xr_vector<LetterWish> m_wanted, m_missed; // since the last Update; a missed one is among the wanted or was before
    xr_vector<DrawnLetter> m_drawn;           // and not on a page yet
    u32 m_missing{};                          // letters a text missed and still has not
    std::unique_ptr<LetterBaker> m_baker;     // from the first face on
};
