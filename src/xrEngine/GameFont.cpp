#include "stdafx.h"
#pragma hdrstop

#include "GameFont.h"
#include "xr_level_controller.h"
#include "Render.h"
#include "StringTable/StringTable.h"

#include "Include/xrRender/UIRender.h"
#include "Include/xrRender/UIShader.h"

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

CGameFont::CGameFont(pcstr shader, pcstr texture, u8 flags)
{
    fCurrentHeight = 0.0f;
    fXStep = 0.0f;
    uFlags = flags;
    Initialize(shader, texture);
}

void CGameFont::Restamp()
{
    static u32 last = 0;
    m_stamp = ++last;
}

void CGameFont::Initialize(pcstr cShader, pcstr cTextureName)
{
    string_path cTexture;

    pcstr _lang = StringTable().GetCurrentFontPrefix().c_str();
    bool is_di = strstr(cTextureName, "ui_font_hud_01") || strstr(cTextureName, "ui_font_hud_02") ||
        strstr(cTextureName, "ui_font_console_02");
    if (_lang && !is_di)
        strconcat(cTexture, cTextureName, _lang);
    else
        xr_strcpy(cTexture, sizeof(cTexture), cTextureName);

    // What waits was laid out with the characters that go.
    Clear();
    uFlags &= ~fsMultibyte;
    m_atlas = {};
    Restamp();

    eCurrentAlignment = alLeft;
    vInterval.set(1.f, 1.f);

    // check ini exist
    string_path fn, buf;
    xr_strcpy(buf, cTexture);
    if (strext(buf))
        *strext(buf) = 0;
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

    fCurrentHeight = fHeight;

    CInifile::Destroy(ini);

    m_shader->create(cShader, cTexture);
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
    const float width = m_characters[code].z * vInterval.x;
    if (!IsMultibyte())
        return width;
    return width - 2.f + (IsNeedSpaceCharacter(code) ? fXStep : 0.f);
}

float CGameFont::Width(const TextSign& sign) const
{
    if (!sign.action)
        return Advance(sign.code);

    float width = 0.f;
    TextSign letter;
    for (TextSigns key(GetActionBinding(static_cast<EGameActions>(sign.code)), IsMultibyte()); key.Next(letter);)
        width += Advance(letter.code);
    return width;
}

float CGameFont::Place(std::string_view text, xr_vector<CTextRun::Glyph>& glyphs, bool& keys) const
{
    float x = 0.f;
    const auto place = [&](u16 code)
    {
        if (!fis_zero(m_characters[code].z))
            glyphs.push_back({x, code});
        x += Advance(code);
    };

    TextSign sign;
    for (TextSigns signs(text, IsMultibyte()); signs.Next(sign);)
    {
        if (!sign.action)
        {
            place(sign.code);
            continue;
        }
        keys = true;
        TextSign letter;
        for (TextSigns key(GetActionBinding(static_cast<EGameActions>(sign.code)), IsMultibyte()); key.Next(letter);)
            place(letter.code);
    }
    return x;
}

bool CGameFont::KnowsAtlas()
{
    return m_atlas.x > 0.f || (m_shader->GetBaseTextureResolution(m_atlas) && m_atlas.x > 0.f && m_atlas.y > 0.f);
}

void CGameFont::Imprint(std::span<const CTextRun::Glyph> glyphs, const Line& line) const
{
    float left = float(iFloor(line.x));
    switch (line.align)
    {
    case alCenter: left -= iFloor(line.width * 0.5f); break;
    case alRight: left -= iFloor(line.width); break;
    }
    left -= 0.5f;
    const float top = float(iFloor(line.y)) - 0.5f, bottom = top + line.height;

    u32 low = line.color;
    if (uFlags & fsGradient)
        low = color_rgba(color_get_R(low) / 2, color_get_G(low) / 2, color_get_B(low) / 2, color_get_A(low));

    static xr_vector<UIVertex> corners;
    corners.clear();
    corners.reserve(glyphs.size() * 4);
    for (const CTextRun::Glyph& glyph : glyphs)
    {
        const Fvector& at = m_characters[glyph.code];
        const float x1 = left + glyph.x, x2 = x1 + at.z;
        const float u1 = at.x / m_atlas.x, u2 = u1 + at.z / m_atlas.x;
        const float v1 = at.y / m_atlas.y, v2 = v1 + fHeight / m_atlas.y;
        corners.push_back({x1, bottom, 0.f, low, u1, v2});
        corners.push_back({x1, top, 0.f, line.color, u1, v1});
        corners.push_back({x2, bottom, 0.f, low, u2, v2});
        corners.push_back({x2, top, 0.f, line.color, u2, v1});
    }
    GEnv.UIRender->DrawQuads(*m_shader, corners, IUIRender::pttTL);
}

void CGameFont::OnRender()
{
    if (m_lines.empty())
        return;

    if (KnowsAtlas())
        for (const Line& line : m_lines)
            Imprint({m_queued.data() + line.first, line.count}, line);
    Clear();
}

void CGameFont::Clear()
{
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
    if (Device.b_is_Active && !run.m_glyphs.empty() && KnowsAtlas())
        Imprint(run.m_glyphs, {.width = run.m_width, .x = x, .y = y, .height = fCurrentHeight, .color = dwCurrentColor,
            .align = eCurrentAlignment});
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
