// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Fonts as outlines (gamedata\fonts\<name>.ttf) and the pictures their letters are drawn from: a picture of distances is
// made once a letter, by the scheduler's workers, and serves every size (docs/dead-air/FONTS.md). A letter whose picture
// is not made yet is not drawn. Everything here is for the thread that draws the interface.
#pragma once

#include "DistanceField.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_unordered_map.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/UIShader.h"

#include <array>
#include <atomic>
#include <memory>

class Task;

struct LetterPicture
{
    float left, top, right, bottom; // in em from the pen: y up, zero on the line the letters stand on
    float u1, v1, u2, v2;
    float advance; // in em
    u32 page;
};

class FontFace
{
    friend class FontFaces;

    enum class State : u8
    {
        Unknown,
        Wanted,
        Empty, // nothing to draw: a space, a letter the font lacks
        Drawn,
    };
    struct Letter
    {
        LetterPicture picture;
        State state;
    };
    using Row = std::array<Letter, 0x100>;

    TrueTypeFont m_font;
    std::array<std::unique_ptr<Row>, 0x100> m_letters; // by the character's upper byte

    Letter& At(char16_t character);

public:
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

    // Null for a letter that has nothing to draw or is not drawn yet.
    const LetterPicture* Picture(FontFace& face, char16_t character)
    {
        const FontFace::Letter& letter = face.At(character);
        if (letter.state == FontFace::State::Drawn)
            return &letter.picture;
        if (letter.state == FontFace::State::Unknown)
            Want(face, character);
        return nullptr;
    }
    void Want(FontFace& face, char16_t character);
    // Puts what the workers have drawn into the pages, and gives them what was asked for since.
    void Update()
    {
        if (m_any_drawn.load(std::memory_order_acquire))
            Collect();
        if (!m_wanted.empty())
            Start();
    }

    IUIShader& Page(u32 page) { return *m_pages[page].shader; }
    u32 Pages() const { return u32(m_pages.size()); }

private:
    struct Wish
    {
        FontFace* face;
        char16_t character;
    };
    struct Drawn
    {
        Wish wish;
        GlyphField field;
    };
    struct SheetPage
    {
        string32 texture;
        FactoryPtr<IUIShader> shader;
        u32 shelf_top{}, shelf_height{}, shelf_end{};
    };
    struct Traced
    {
        shared_str face;
        float size, baseline;
        u32 checksum;
    };

    void Start();
    void DrawNext(Task& all);
    void Collect();
    void AddPage();
    void Place(const Drawn& drawn);

    xr_unordered_map<xr_string, std::unique_ptr<FontFace>> m_faces;
    xr_unordered_map<xr_string, Traced> m_traced; // by the name of the atlas
    xr_vector<SheetPage> m_pages;
    xr_vector<Wish> m_wanted;

    // A few chains of tasks, a letter each, so that neither a worker nor who waits for one is held for long.
    Lock m_lock;
    xr_vector<Wish> m_waiting; // under the lock, the last is the next
    xr_vector<Drawn> m_drawn;  // under the lock
    u32 m_chains{};            // under the lock
    Task* m_all{};             // is finished when the chains are
    std::atomic<bool> m_any_drawn{};
};
