#include "stdafx.h"
#pragma hdrstop

#include "GameFont.h"
#include "xr_level_controller.h"
#include "Render.h"
#include "xrCore/Tuning.h"
#include "xrLocalization/Languages.h"
#include "xrLocalization/StringTable.h"

#include "Include/xrRender/UIRender.h"
#include "Include/xrRender/UIShader.h"

namespace
{
// How many lines the screen has that a texel of a font is a pixel of. On any other a text takes the same share of the
// screen, and its letters come from their outlines, as sharp as the screen can show them.
constexpr u32 kTextureLines = 1080;

// The textures of letters that go by a rule of their own, by a part of their names (configs\engine\font_textures.ltx).
struct FontTextures
{
    xr_vector<shared_str> of_all_languages, of_whole_pixels;

    void Read(const Tuning::Section& in)
    {
        in(of_all_languages, "of_all_languages");
        in(of_whole_pixels, "of_whole_pixels");
    }
};
const Tuning::Table<FontTextures> g_font_textures{"engine_font_textures"};

bool has_one_of(pcstr texture, const xr_vector<shared_str>& names)
{
    return std::ranges::any_of(names, [texture](const shared_str& name) { return strstr(texture, name.c_str()) != nullptr; });
}

// What texts of the language are made of: the letters 0x20 to 0xff of its page, or, for one that has no page, those of ASCII
// and of its keyboard.
void want_letters(FontFaces& faces, FontFace& face, CodePage page)
{
    for (u32 byte = 0x20; byte < (page == CodePage::Utf8 ? 0x7Fu : 0x100u); ++byte)
        faces.Want(face, CharacterOf(u8(byte), page));
    if (page == CodePage::Utf8)
        for (const auto& row : Localization::current().keyboard.keys)
            for (const char32_t key : row)
                for (const char16_t letter : {char16_t(key), UpperOf(char16_t(key))})
                    if (letter)
                        faces.Want(face, letter);
    faces.Update(Device.dwFrame);
}
} // namespace

CGameFont::CGameFont(pcstr section, u8 flags)
{
    fCurrentHeight = 0.0f;
    fXStep = 0.0f;
    uFlags = flags;
    Initialize(pSettings->r_string(section, "shader"), pSettings->r_string(section, "texture"));
    if (pSettings->line_exist(section, "size"))
    {
        float sz = pSettings->r_float(section, "size");
        if (uFlags & fsDeviceIndependent)
            SetHeightI(sz);
        else
            SetHeight(sz);
    }
    if (pSettings->line_exist(section, "interval"))
        SetInterval(pSettings->r_fvector2(section, "interval"));
}

CGameFont::CGameFont(pcstr shader, pcstr texture, u8 flags, float em)
{
    fCurrentHeight = 0.0f;
    fXStep = 0.0f;
    uFlags = flags;
    Initialize(shader, texture, em);
}

void CGameFont::Restamp()
{
    static u32 last = 0;
    m_stamp = ++last;
}

void CGameFont::Initialize(pcstr cShader, pcstr cTextureName, float em)
{
    string_path cTexture;

    const shared_str _lang = StringTable().GetCurrentFontPrefix();
    const bool is_di = has_one_of(cTextureName, g_font_textures->of_all_languages);
    if (_lang && !is_di)
        strconcat(cTexture, cTextureName, _lang.c_str());
    else
        xr_strcpy(cTexture, sizeof(cTexture), cTextureName);

    // What waits was laid out with the characters that go.
    Clear();
    uFlags &= ~fsMultibyte;
    m_atlas = {};
    m_face = {};
    m_unicode = false;
    m_page = StringTable().GetCodePage();
    Restamp();

    eCurrentAlignment = alLeft;
    vInterval.set(1.f, 1.f);

    // check ini exist
    string_path fn, buf;
    xr_strcpy(buf, cTexture);
    if (strext(buf))
        *strext(buf) = 0;
    if (!is_di && _lang.size() && !FS.exist(fn, "$game_textures$", buf, ".ini"))
    {
        Msg("! [fonts] there is no %s: the letters of the font without the suffix are taken", fn);
        xr_strcpy(cTexture, sizeof(cTexture), cTextureName);
        xr_strcpy(buf, cTexture);
        if (strext(buf))
            *strext(buf) = 0;
    }
    R_ASSERT2(FS.exist(fn, "$game_textures$", buf, ".ini"), fn);
    CInifile* ini = CInifile::Create(fn);

    m_characters.assign(0x100, {});

    if (ini->section_exist("mb_symbol_coords"))
    {
        m_characters.assign(0x10000, {});
        uFlags |= fsMultibyte;
        fHeight = ini->r_float("mb_symbol_coords", "height");

        fXStep = ceil(fHeight / 2.0f);

        // Searching for the first valid character

        Fvector vFirstValid = {0, 0, 0};

        if (ini->line_exist("mb_symbol_coords", "09608"))
        {
            Fvector v = ini->r_fvector3("mb_symbol_coords", "09608");
            vFirstValid.set(v.x, v.y, 1 + v[2] - v[0]);
        }
        else
            for (u32 i = 0; i < m_characters.size(); i++)
            {
                xr_sprintf(buf, sizeof(buf), "%05d", i);
                if (ini->line_exist("mb_symbol_coords", buf))
                {
                    Fvector v = ini->r_fvector3("mb_symbol_coords", buf);
                    vFirstValid.set(v.x, v.y, 1 + v[2] - v[0]);
                    break;
                }
            }

        // Filling entire character table

        for (u32 i = 0; i < m_characters.size(); i++)
        {
            xr_sprintf(buf, sizeof(buf), "%05d", i);
            if (ini->line_exist("mb_symbol_coords", buf))
            {
                Fvector v = ini->r_fvector3("mb_symbol_coords", buf);
                m_characters[i].set(v.x, v.y, 1 + v[2] - v[0]);
            }
            else
                m_characters[i] = vFirstValid; // "unassigned" unprintable characters
        }

        // Special case for space
        m_characters[0x0020].set(0, 0, 0);
        // Special case for ideographic space
        m_characters[0x3000].set(0, 0, 0);
    }
    else if (ini->section_exist("symbol_coords"))
    {
        float d = 0.0f;

        fHeight = ini->r_float("symbol_coords", "height");
        for (u32 i = 0; i < m_characters.size(); i++)
        {
            xr_sprintf(buf, sizeof(buf), "%03d", i);
            Fvector v = ini->r_fvector3("symbol_coords", buf);
            m_characters[i].set(v.x, v.y, v[2] - v[0] + d);
        }
    }
    else
    {
        if (ini->section_exist("char widths"))
        {
            fHeight = ini->r_float("char widths", "height");
            int cpl = 16;
            for (u32 i = 0; i < m_characters.size(); i++)
            {
                xr_sprintf(buf, sizeof(buf), "%d", i);
                float w = ini->r_float("char widths", buf);
                m_characters[i].set((i % cpl) * fHeight, (i / cpl) * fHeight, w);
            }
        }
        else
        {
            R_ASSERT(ini->section_exist("font_size"));
            fHeight = ini->r_float("font_size", "height");
            float width = ini->r_float("font_size", "width");
            const int cpl = ini->r_s32("font_size", "cpl");
            for (u32 i = 0; i < m_characters.size(); i++)
                m_characters[i].set((i % cpl) * width, (i / cpl) * fHeight, width);
        }
    }

    CInifile::Destroy(ini);

    // A picture holds the letters of one page: a language in UTF-8 is drawn from the outlines alone.
    const bool outlines = m_page == CodePage::Utf8 && !IsMultibyte();
    m_scale = float(Device.dwHeight) / float(kTextureLines);
    if (em > 0.f || Device.dwHeight != kTextureLines || outlines)
    {
        if (!m_faces)
            m_faces = FontFaces::Shared();
        if (em > 0.f)
        {
            // The letters of every language are as large beside each other as in the textures of the game. A line of a
            // texture nobody measured is about as high as its em.
            const float own = m_faces->EmOfAtlas(cTextureName);
            m_scale = em / (own > 0.f ? own : fHeight);
        }
        if (outlines)
        {
            m_faces->StandIn(Localization::current().font.c_str());
            m_face = m_faces->OfAnyAtlas(cTexture, fHeight);
        }
        else if (!IsMultibyte() && (!xr_strcmp(cShader, "font") || !xr_strcmp(cShader, "hud\\font")))
            m_face = m_faces->OfAtlas(cTexture);
    }
    // Letters of whole pixels stay so.
    if (has_one_of(cTextureName, g_font_textures->of_whole_pixels))
        m_scale = std::max(float(iFloor(m_scale + 0.5f)), 1.f);
    fHeight *= m_scale;
    fXStep *= m_scale;
    for (Fvector& character : m_characters)
        character.z *= m_scale;
    if (m_face)
    {
        m_face.size *= m_scale;
        m_face.baseline = float(iFloor(m_face.baseline * m_scale + 0.5f));
        if (outlines)
        {
            m_characters.clear();
            m_unicode = true;
        }
        want_letters(*m_faces, *m_face.face, m_page);
    }

    fCurrentHeight = fHeight;
    m_shader->create(cShader, cTexture);
}

void CGameFont::UseFace(pcstr face, float size)
{
    if (!m_faces)
        m_faces = FontFaces::Shared();
    FontFace* const own = m_faces->Open(face);
    if (!own)
        return;
    const float line = std::max(own->Ascent() + own->Descent(), 0.1f);
    if (size <= 0.f)
        size = fHeight / line;

    Clear();
    Restamp();
    uFlags &= ~fsMultibyte;
    m_characters.clear();
    m_unicode = true;
    m_face = {own, size, float(iFloor(own->Ascent() * size + 0.5f))};
    fHeight = fCurrentHeight = float(iCeil(line * size));
    want_letters(*m_faces, *own, m_page);
}

static inline float DI2PX(float x)
{
    return float(iFloor((x + 1) * float(Device.dwWidth) * 0.5f));
}
static inline float DI2PY(float y)
{
    return float(iFloor((y + 1) * float(Device.dwHeight) * 0.5f));
}

void CGameFont::OutSet(float x, float y)
{
    fCurrentX = x;
    fCurrentY = y;
}

void CGameFont::OutSetI(float x, float y) { OutSet(DI2PX(x), DI2PY(y)); }

void CGameFont::SetInterval(float x, float y)
{
    if (vInterval.x != x)
        Restamp();
    vInterval.set(x, y);
}

float CGameFont::Advance(u16 code) const
{
    const float width = Cell(code) * vInterval.x;
    if (!IsMultibyte())
        return width;
    return width - 2.f * m_scale + (IsNeedSpaceCharacter(code) ? fXStep : 0.f);
}

float CGameFont::Width(const TextSign& sign) const
{
    if (!sign.action)
        return Advance(sign.code);

    float width = 0.f;
    TextSign letter;
    for (TextSigns key = Signs(GetActionBinding(static_cast<EGameActions>(sign.code))); key.Next(letter);)
        width += Advance(CodeOf(key, letter.code));
    return width;
}

float CGameFont::Place(std::string_view text, xr_vector<CTextRun::Glyph>& glyphs, bool& keys) const
{
    float x = 0.f;
    const auto place = [&](u16 code)
    {
        if (!fis_zero(Cell(code)))
            glyphs.push_back({x, code});
        x += Advance(code);
    };

    TextSign sign;
    for (TextSigns signs = Signs(text); signs.Next(sign);)
    {
        if (!sign.action)
        {
            place(CodeOf(signs, sign.code));
            continue;
        }
        keys = true;
        TextSign letter;
        for (TextSigns key = Signs(GetActionBinding(static_cast<EGameActions>(sign.code))); key.Next(letter);)
            place(CodeOf(key, letter.code));
    }
    return x;
}

bool CGameFont::KnowsAtlas()
{
    return m_face || m_atlas.x > 0.f || (m_shader->GetBaseTextureResolution(m_atlas) && m_atlas.x > 0.f && m_atlas.y > 0.f);
}

void CGameFont::Imprint(std::span<const CTextRun::Glyph> glyphs, const Line& line) const
{
    float left = float(iFloor(line.x));
    switch (line.align)
    {
    case alCenter: left -= iFloor(line.width * 0.5f); break;
    case alRight: left -= iFloor(line.width); break;
    default: break;
    }
    left -= 0.5f;
    const float top = float(iFloor(line.y)) - 0.5f, bottom = top + line.height;

    u32 low = line.color;
    if (uFlags & fsGradient)
        low = color_rgba(color_get_R(low) / 2, color_get_G(low) / 2, color_get_B(low) / 2, color_get_A(low));

    if (m_face)
    {
        ImprintLetters(glyphs, left, top, line.height / fHeight, line.color, low);
        return;
    }

    static xr_vector<UIVertex> corners;
    corners.clear();
    corners.reserve(glyphs.size() * 4);
    for (const CTextRun::Glyph& glyph : glyphs)
    {
        const Fvector& at = m_characters[glyph.code];
        const float x1 = left + glyph.x, x2 = x1 + at.z;
        const float u1 = at.x / m_atlas.x, u2 = u1 + at.z / (m_scale * m_atlas.x);
        const float v1 = at.y / m_atlas.y, v2 = v1 + fHeight / (m_scale * m_atlas.y);
        corners.push_back({x1, bottom, 0.f, low, u1, v2});
        corners.push_back({x1, top, 0.f, line.color, u1, v1});
        corners.push_back({x2, bottom, 0.f, low, u2, v2});
        corners.push_back({x2, top, 0.f, line.color, u2, v1});
    }
    GEnv.UIRender->DrawQuads(*m_shader, corners, IUIRender::pttTL);
}

void CGameFont::ImprintLetters(
    std::span<const CTextRun::Glyph> glyphs, float left, float top, float stretch, u32 high, u32 low) const
{
    m_faces->Begin(Device.dwFrame);
    static xr_vector<UIVertex> corners;
    corners.clear();
    corners.reserve(glyphs.size() * 4);
    for (const CTextRun::Glyph& glyph : glyphs)
    {
        const char16_t character = m_unicode ? char16_t(glyph.code) : CharacterOf(u8(glyph.code), m_page);
        bool coming = false;
        const LetterPicture* letter = m_faces->Picture(*m_face.face, character, coming);
        s_missed += coming;
        if (!letter)
            continue;
        // In the middle of the room the character has.
        const float pen = left + glyph.x + (m_unicode ? 0.f : (m_characters[glyph.code].z - letter->advance * m_face.size) * 0.5f);
        const float x1 = pen + letter->left * m_face.size, x2 = pen + letter->right * m_face.size;
        const float y1 = top + (m_face.baseline - letter->top * m_face.size) * stretch;
        const float y2 = top + (m_face.baseline - letter->bottom * m_face.size) * stretch;
        corners.push_back({x1, y2, 0.f, low, letter->u1, letter->v2});
        corners.push_back({x1, y1, 0.f, high, letter->u1, letter->v1});
        corners.push_back({x2, y2, 0.f, low, letter->u2, letter->v2});
        corners.push_back({x2, y1, 0.f, high, letter->u2, letter->v1});
    }
    if (!corners.empty())
        GEnv.UIRender->DrawQuads(m_faces->Shader(), corners, IUIRender::pttTL);
}

void CGameFont::OnRender()
{
    if (m_lines.empty())
        return;

    if (KnowsAtlas())
        for (const Line& line : m_lines)
            Imprint({m_queued.data() + line.first, line.count}, line);
    else
        ++s_missed;
    Clear();
}

void CGameFont::Begin() { FontFaces::Shared()->Begin(Device.dwFrame); }

void CGameFont::Clear()
{
    s_waiting -= u32(m_lines.size());
    m_lines.clear();
    m_queued.clear();
}

void CGameFont::Layout(CTextRun& run, std::string_view text) const
{
    bool keys = false;
    run.m_glyphs.clear();
    run.m_width = Place(text, run.m_glyphs, keys);
    run.m_stamp = keys ? 0 : m_stamp;
}

void CGameFont::Draw(const CTextRun& run, float x, float y)
{
    OnRender();
    // In a window without the focus too: the loading screen keeps the pictures of its texts.
    if (run.m_glyphs.empty())
        return;
    if (KnowsAtlas())
        Imprint(run.m_glyphs, {.width = run.m_width, .x = x, .y = y, .height = fCurrentHeight, .color = dwCurrentColor,
            .align = eCurrentAlignment});
    else
        ++s_missed;
}

u32 CGameFont::CutToWidth(float width, std::string_view text) const
{
    u32 fits = 0;
    float taken = 0.f;
    ForEachSign(text, [&](const TextSign& sign, float sign_width)
    {
        taken += sign_width;
        if (taken > width)
            return false;
        fits = sign.end;
        return true;
    });
    return fits;
}

void CGameFont::MasterOut(bool bCheckDevice, bool bUseCoords, bool bScaleCoords, bool bUseSkip, float _x, float _y,
    float _skip, pcstr fmt, va_list p)
{
    if (bCheckDevice && (!Device.b_is_Active))
        return;

    string1024 text;
    const int size = vsnprintf(text, sizeof(text), fmt, p);
    if (size < 0)
        return;

    if (size)
    {
        Line line;
        line.x = (bUseCoords ? (bScaleCoords ? (DI2PX(_x)) : _x) : fCurrentX);
        line.y = (bUseCoords ? (bScaleCoords ? (DI2PY(_y)) : _y) : fCurrentY);
        line.color = dwCurrentColor;
        line.height = fCurrentHeight;
        line.align = eCurrentAlignment;
        line.first = u32(m_queued.size());
        bool keys = false;
        line.width = Place({text, std::min(size_t(size), sizeof(text) - 1)}, m_queued, keys);
        line.count = u32(m_queued.size()) - line.first;
        m_lines.push_back(line);
        ++s_waiting;
    }

    if (bUseSkip)
        OutSkip(_skip);
}

#define MASTER_OUT(CHECK_DEVICE, USE_COORDS, SCALE_COORDS, USE_SKIP, X, Y, SKIP, FMT)    \
    \
{                                                                                 \
        va_list p;                                                                       \
        va_start(p, fmt);                                                                \
        MasterOut(CHECK_DEVICE, USE_COORDS, SCALE_COORDS, USE_SKIP, X, Y, SKIP, FMT, p); \
        va_end(p);                                                                       \
    \
}

void __cdecl CGameFont::OutI(float _x, float _y, pcstr fmt, ...)
{
    MASTER_OUT(false, true, true, false, _x, _y, 0.0f, fmt);
};

void __cdecl CGameFont::Out(float _x, float _y, pcstr fmt, ...)
{
    MASTER_OUT(true, true, false, false, _x, _y, 0.0f, fmt);
};

void __cdecl CGameFont::OutNext(pcstr fmt, ...) { MASTER_OUT(true, false, false, true, 0.0f, 0.0f, 1.0f, fmt); };
void CGameFont::OutNextVA(pcstr format, va_list args)
{
    MasterOut(true, false, false, true, 0.0f, 0.0f, 1.0f, format, args);
}

void CGameFont::OutSkip(float val) { fCurrentY += val * CurrentHeight_(); }
float CGameFont::SizeOf_(pcstr s)
{
    float width = 0.f;
    if (s)
        ForEachSign(s, [&](const TextSign&, float sign_width) { width += sign_width; return true; });
    return width;
}

float CGameFont::CurrentHeight_() { return fCurrentHeight * vInterval.y; }
void CGameFont::SetHeightI(float S)
{
    VERIFY(uFlags & fsDeviceIndependent);
    fCurrentHeight = S * Device.dwHeight;
};

void CGameFont::SetHeight(float S)
{
    VERIFY(uFlags & fsDeviceIndependent);
    fCurrentHeight = S;
};
