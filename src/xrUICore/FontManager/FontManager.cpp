#include "pch.hpp"
#include "FontManager.h"
#include "ControlDefaults.h"
#include "xrEngine/GameFont.h"

#include <algorithm>

namespace
{
struct GameFonts
{
    xr_vector<std::pair<xr_string, shared_str>> sections; // of the fonts by their names

    void Read(const Tuning::Section& in)
    {
        in.each([this](const pcstr name, const pcstr section) { sections.emplace_back(name, section); });
    }

    pcstr Section(const std::string_view name) const
    {
        const auto it = std::ranges::find(sections, name, &std::pair<xr_string, shared_str>::first);
        R_ASSERT3(it != sections.end(), "There is no section for a font", xr_string(name).c_str());
        return it->second.c_str();
    }
};
const Tuning::Table<GameFonts> g_fonts{"engine_game_fonts"};
} // namespace

struct CFontManager::Known
{
    std::string_view name;
    CGameFont* CFontManager::*font;
    u8 flags{};
};

// In the order they are drawn.
const CFontManager::Known CFontManager::s_known[] =
{
    { "medium",      &CFontManager::pFontMedium },
    { "di",          &CFontManager::pFontDI, CGameFont::fsGradient | CGameFont::fsDeviceIndependent },
    { "arial_14",    &CFontManager::pFontArial14 },
    { "graffiti19",  &CFontManager::pFontGraffiti19Russian },
    { "graffiti22",  &CFontManager::pFontGraffiti22Russian },
    { "letterica16", &CFontManager::pFontLetterica16Russian },
    { "letterica18", &CFontManager::pFontLetterica18Russian },
    { "graffiti32",  &CFontManager::pFontGraffiti32Russian },
    { "graffiti50",  &CFontManager::pFontGraffiti50Russian },
    { "letterica25", &CFontManager::pFontLetterica25 },
    { "small",       &CFontManager::pFontStat, CGameFont::fsDeviceIndependent },
};

CFontManager::CFontManager() { InitializeFonts(); }

CFontManager::~CFontManager()
{
    for (const Known& known : s_known)
        xr_delete(this->*known.font);
}

void CFontManager::InitializeFonts()
{
    for (const Known& known : s_known)
        InitializeFont(this->*known.font, known, 0.f);
    for (Sized& sized : m_sized)
    {
        CGameFont* font = sized.font.get();
        InitializeFont(font, *sized.known, sized.size);
    }
}

void CFontManager::InitializeFont(CGameFont*& font, const Known& known, float size)
{
    const pcstr section = g_fonts->Section(known.name);
    // The largest letters there are: CGameFont makes them as large as the screen asks.
    const pcstr texture = pSettings->r_string(section, pSettings->line_exist(section, "texture1600") ? "texture1600" : "texture");
    const pcstr shader = pSettings->r_string(section, "shader");
    const float unit = float(Device.dwHeight) / UI_BASE_HEIGHT;

    if (font)
        font->Initialize(shader, texture, size * unit);
    else
        font = xr_new<CGameFont>(shader, texture, known.flags, size * unit);

    if (pSettings->line_exist(section, "face"))
        font->UseFace(pSettings->r_string(section, "face"),
            (size > 0.f ? size : pSettings->read_if_exists<float>(section, "face_size", 0.f)) * unit);

    if (size <= 0.f && pSettings->line_exist(section, "size"))
    {
        const float height = pSettings->r_float(section, "size");
        if (known.flags & CGameFont::fsDeviceIndependent)
            font->SetHeightI(height);
        else
            font->SetHeight(height);
    }
    if (pSettings->line_exist(section, "interval"))
        font->SetInterval(pSettings->r_fvector2(section, "interval"));
}

CGameFont* CFontManager::Find(std::string_view name, float size)
{
    const auto known = std::ranges::find(s_known, name, &Known::name);
    if (known == std::end(s_known))
        return nullptr;
    if (size <= 0.f)
        return this->*known->font;

    for (const Sized& sized : m_sized)
        if (sized.known == known && fsimilar(sized.size, size))
            return sized.font.get();

    CGameFont* font = nullptr;
    InitializeFont(font, *known, size);
    m_sized.push_back({known, size, std::unique_ptr<CGameFont>(font)});
    return font;
}

CGameFont* CFontManager::Get(const shared_str& name)
{
    CGameFont* const font = Find(name.c_str());
    R_ASSERT3(font, "There is no font of this name", name.c_str());
    return font;
}

CGameFont* CFontManager::Usual() { return Get(ui::g_control_defaults->font); }

void CFontManager::Render()
{
    for (const Known& known : s_known)
        (this->*known.font)->OnRender();
    for (const Sized& sized : m_sized)
        sized.font->OnRender();
}

void CFontManager::OnUIReset() { InitializeFonts(); }
