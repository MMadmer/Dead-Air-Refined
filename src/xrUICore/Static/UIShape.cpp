// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "UIShape.h"

#include "Include/xrRender/UIRender.h"
#include "Include/xrRender/UIShader.h"
#include "xrCommon/xr_hash_map.h"
#include "xrUICore/Paint/UICanvas.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrCore/Text/PathParts.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/XR_IOConsole.h"

namespace
{
using Kind = SUIShapeStyle::Kind;

struct ThemeColours
{
    float light_most, shade_most, tint_most, grey_under;

    void Read(const Tuning::Section& in)
    {
        in(light_most, "light_most");
        in(shade_most, "shade_most");
        in(tint_most, "tint_most");
        in(grey_under, "grey_under", EPS_L);
    }
};
const Tuning::Table<ThemeColours> g_theme_colours{"engine_theme_colours"};

struct ShapeSizes
{
    float mark, icon_line, bar, thumb_least;

    void Read(const Tuning::Section& in)
    {
        in.beside("engine_shape_mark")(mark, "size");
        in.beside("engine_icon_button")(icon_line, "line");
        in(bar, "shape_bar");
        in(thumb_least, "shape_thumb_least");
    }
};
const Tuning::Table<ShapeSizes> g_shape_sizes{"engine_scroll_bar"};

constexpr std::pair<pcstr, Kind> kinds[] = {{"box", Kind::Box}, {"star", Kind::Star}, {"search", Kind::Search},
    {"check", Kind::Check}, {"cross", Kind::Cross}, {"chevron", Kind::Chevron}, {"gasmask", Kind::GasMask},
    {"trefoil", Kind::Trefoil}, {"grid", Kind::Grid}, {"pistol", Kind::Pistol}, {"helmet", Kind::Helmet},
    {"cutlery", Kind::Cutlery}, {"medkit", Kind::Medkit}, {"gem", Kind::Gem}, {"gear", Kind::Gear},
    {"sort", Kind::Sort}, {"biohazard", Kind::Biohazard}, {"bolt", Kind::Bolt}, {"flame", Kind::Flame},
    {"psi", Kind::Psi}, {"claw", Kind::Claw}, {"bullet", Kind::Bullet}, {"impact", Kind::Impact},
    {"burst", Kind::Burst}, {"heart", Kind::Heart}, {"drop", Kind::Drop}, {"runner", Kind::Runner},
    {"weight", Kind::Weight}, {"clock", Kind::Clock}, {"wrench", Kind::Wrench}, {"crosshair", Kind::Crosshair},
    {"hand", Kind::Hand}, {"gauge", Kind::Gauge}, {"shield", Kind::Shield}, {"cartridge", Kind::Cartridge},
    {"moon", Kind::Moon}, {"upgrade", Kind::Upgrade}, {"pin", Kind::Pin}, {"keyboard", Kind::Keyboard}, {"scales", Kind::Scales},
    {"dpad", Kind::DPad}, {"pad_circle", Kind::PadCircle}, {"pad_square", Kind::PadSquare},
    {"pad_triangle", Kind::PadTriangle}, {"pad_cross", Kind::PadCross}, {"pad_stick", Kind::PadStick},
    {"pad_menu", Kind::PadMenu}, {"pad_view", Kind::PadView}, {"pad_touch", Kind::PadTouch},
    {"pad_letters", Kind::PadLetters}, {"pad_shoulder", Kind::PadShoulder},
    {"globe", Kind::Globe}, {"again", Kind::Again}, {"warning", Kind::Warning}, {"bin", Kind::Bin},
    {"stand", Kind::Stand}, {"crouch", Kind::Crouch}, {"paw", Kind::Paw}, {"exit", Kind::Exit}, {"stash", Kind::Stash},
    {"swords", Kind::Swords}, {"grenade", Kind::Grenade}, {"lamp", Kind::Lamp}, {"goggles", Kind::Goggles}, {"pack", Kind::Pack},
    {"sound", Kind::Sound}, {"radio", Kind::Radio}, {"rifle", Kind::Rifle}, {"knife", Kind::Knife}, {"binocular", Kind::Binocular},
    {"lock", Kind::Lock}, {"door", Kind::Door}, {"steer", Kind::Steer}, {"bed", Kind::Bed}, {"talk", Kind::Talk}, {"drag", Kind::Drag},
    {"disk", Kind::Disk}, {"flask", Kind::Flask}, {"void", Kind::Void},
    {"head", Kind::Head}, {"arm", Kind::Arm}, {"plus", Kind::Plus}, {"healed_drop", Kind::HealedDrop},
    {"dose_out", Kind::DoseOut}, {"kill", Kind::Kill},
    {"hue_wheel", Kind::HueWheel}, {"gradient", Kind::Gradient}, {"hue_bar", Kind::HueBar}, {"hit_arc", Kind::HitArc}, {"sector", Kind::Sector},
    {"glass", Kind::Glass}, {"well", Kind::Well}, {"plate", Kind::Plate}, {"slab", Kind::Slab}, {"pressed", Kind::Pressed},
    {"rail", Kind::Rail}, {"net", Kind::Net}, {"raster", Kind::Raster}, {"scan", Kind::Scan}, {"stencil", Kind::Stencil},
    {"torn", Kind::Torn}, {"crosses", Kind::Crosses}, {"ticks", Kind::Ticks},
    {"wheel", Kind::Wheel}, {"sector_frame", Kind::SectorFrame}, {"rim_ticks", Kind::RimTicks}, {"dial", Kind::Dial}};
static_assert(std::size(kinds) == size_t(Kind::Count), "every kind has a name");

// The lengths and the shares a node may give, each a bit of what it gives; the other bits follow them.
constexpr std::pair<pcstr, float SUIShapeStyle::*> numbers[] = {{"border", &SUIShapeStyle::border},
    {"radius", &SUIShapeStyle::radius}, {"soft", &SUIShapeStyle::soft}, {"fraction", &SUIShapeStyle::fraction},
    {"segment", &SUIShapeStyle::segment}, {"gap", &SUIShapeStyle::gap}, {"grain", &SUIShapeStyle::grain},
    {"depth", &SUIShapeStyle::depth}, {"soot", &SUIShapeStyle::soot}, {"ends", &SUIShapeStyle::ends},
    {"from", &SUIShapeStyle::from}, {"every", &SUIShapeStyle::every}, {"turn", &SUIShapeStyle::turn},
    {"mark_size", &SUIShapeStyle::markSize},
    {"frame_out", &SUIShapeStyle::frameOut}};
constexpr std::pair<pcstr, u32 SUIShapeStyle::*> colours[] = {{"fill", &SUIShapeStyle::fill}, {"line", &SUIShapeStyle::line},
    {"mark_color", &SUIShapeStyle::markColor}, {"frame", &SUIShapeStyle::frame}};
constexpr u32 number_bit(size_t i) { return 1u << i; }
constexpr u32 colour_bit(size_t i) { return 1u << (std::size(numbers) + i); }
constexpr u32 fKind = 1u << (std::size(numbers) + std::size(colours));
constexpr u32 fMark = fKind << 1;
constexpr u32 fSides = fKind << 2;
constexpr u32 fText = SUIShapeSkin::TextSet;
static_assert(fSides < fText);

struct SPartial
{
    SUIShapeStyle style;
    u32 text{};
    u32 mask{};
};

SPartial read_partial(const CUIXml& xml, pcstr path, size_t index)
{
    SPartial p;
    if (cpcstr v = xml.ReadAttrib(path, index, "kind", nullptr))
    {
        p.style.kind = UIShape::ParseKind(v, Kind::Box);
        p.mask |= fKind;
    }
    const auto colour = [&](pcstr name, u32& out, u32 bit)
    {
        if (cpcstr v = xml.ReadAttrib(path, index, name, nullptr))
        {
            out = UIShape::ParseColor(v, out);
            p.mask |= bit;
        }
    };
    for (size_t i = 0; i != std::size(colours); ++i)
        colour(colours[i].first, p.style.*colours[i].second, colour_bit(i));
    colour("text", p.text, fText);
    for (size_t i = 0; i != std::size(numbers); ++i)
    {
        if (!xml.ReadAttrib(path, index, numbers[i].first, nullptr))
            continue;
        float& out = p.style.*numbers[i].second;
        out = xml.ReadAttribFlt(path, index, numbers[i].first, out);
        p.mask |= number_bit(i);
    }
    if (cpcstr v = xml.ReadAttrib(path, index, "mark", nullptr))
    {
        using Mark = SUIShapeStyle::Mark;
        p.style.mark = !xr_stricmp(v, "low") ? Mark::Low : !xr_stricmp(v, "left") ? Mark::Left :
            !xr_stricmp(v, "top")            ? Mark::Top : Mark::None;
        p.mask |= fMark;
    }
    if (cpcstr v = xml.ReadAttrib(path, index, "sides", nullptr))
    {
        constexpr std::pair<char, SUIShapeStyle::Side> letters[] = {{'l', SUIShapeStyle::sideLeft},
            {'r', SUIShapeStyle::sideRight}, {'t', SUIShapeStyle::sideTop}, {'b', SUIShapeStyle::sideBottom}};
        p.style.sides = 0;
        for (const auto& [letter, side] : letters)
            if (strchr(v, letter))
                p.style.sides |= side;
        p.mask |= fSides;
    }
    return p;
}

void apply(SUIShapeStyle& style, u32& text, const SPartial& p, u32 mask)
{
    mask &= p.mask;
    for (size_t i = 0; i != std::size(numbers); ++i)
        if (mask & number_bit(i))
            style.*numbers[i].second = p.style.*numbers[i].second;
    for (size_t i = 0; i != std::size(colours); ++i)
        if (mask & colour_bit(i))
            style.*colours[i].second = p.style.*colours[i].second;
    if (mask & fKind)
        style.kind = p.style.kind;
    if (mask & fMark)
        style.mark = p.style.mark;
    if (mask & fSides)
        style.sides = p.style.sides;
    if (mask & fText)
        text = p.text;
}

constexpr pcstr state_names[SUIShapeSkin::Count] = {"normal", "highlight", "pushed", "checked", "disabled"};

// =================================================================================================

// A picture of the game's own that a look stands for.
struct SPicture
{
    shared_str sheet, style;
    float x, y; // where the sheet holds it
};

struct SSheet
{
    xr_vector<u32> own; // the checksums the game's own file is known by
    enum : u8 { Unknown, Own, Other } state{Unknown};
};

struct STheme
{
    xr_map<shared_str, SPicture> pictures; // by the described texture they begin with, in small letters
    xr_map<shared_str, SSheet> sheets;
    xr_map<shared_str, SUIShapeSkin> skins;
    xr_map<shared_str, u32> colors;
    xr_map<shared_str, u32> seeds; // of the look the colours were written for
    xr_vector<UITheme::SPalette> palettes;
    const UITheme::SPalette* palette{};
    UITheme::SPalette contrast; // for who does not see well, over whatever is chosen
    bool loaded{};
};

STheme& theme()
{
    static STheme instance;
    return instance;
}

// The palette the player chose; none: the first of ui_themes.xml.
shared_str& chosen_palette()
{
    static shared_str name;
    return name;
}

// the seeds the player chose himself, over those of the palette; they outlive a reload
xr_map<shared_str, u32>& seed_overrides()
{
    static xr_map<shared_str, u32> overrides;
    return overrides;
}

u32 unknown_color(pcstr text, u32 fallback)
{
    static xr_flat_hash_set<shared_str> named;
    if (named.insert(shared_str(text)).second)
        Msg("! [ui] unknown colour [%s]", text);
    return fallback;
}

struct SHsv
{
    float h, s, v; // h in turns
};

SHsv to_hsv(u32 c)
{
    const float r = color_get_R(c) / 255.f, g = color_get_G(c) / 255.f, b = color_get_B(c) / 255.f;
    const float mx = std::max({ r, g, b }), mn = std::min({ r, g, b }), d = mx - mn;
    SHsv out{ 0.f, mx > 0.f ? d / mx : 0.f, mx };
    if (d > 0.f)
    {
        const float h = mx == r ? (g - b) / d : (mx == g ? 2.f + (b - r) / d : 4.f + (r - g) / d);
        out.h = h / 6.f - std::floor(h / 6.f);
    }
    return out;
}

u32 from_hsv(SHsv c, u32 alpha)
{
    const float h = (c.h - std::floor(c.h)) * 6.f;
    const float f = h - std::floor(h);
    const float p = c.v * (1.f - c.s), q = c.v * (1.f - c.s * f), t = c.v * (1.f - c.s * (1.f - f));
    float r, g, b;
    switch (int(h) % 6)
    {
    case 0: r = c.v, g = t, b = p; break;
    case 1: r = q, g = c.v, b = p; break;
    case 2: r = p, g = c.v, b = t; break;
    case 3: r = p, g = q, b = c.v; break;
    case 4: r = t, g = p, b = c.v; break;
    default: r = c.v, g = p, b = q; break;
    }
    return color_rgba(iFloor(r * 255.f + .5f), iFloor(g * 255.f + .5f), iFloor(b * 255.f + .5f), alpha);
}
// How a colour goes with its seed.
enum class Follow : u8
{
    Shade, // a surface: as light as the seed makes it
    Tint, // text over surfaces: keeps its light, takes little of the hue
    Light, // the accent and its kin: as light and as saturated as the seed
};

// A colour of the theme turned the way its seed was turned from the theme's own. The theme's own seeds are almost grey, so
// the hue is the chosen seed's and the saturation scales up to a limit: a surface stays a shade, not a paint.
u32 follow(u32 value, u32 seed_default, u32 seed_now, Follow how)
{
    if ((seed_default & 0x00FFFFFF) == (seed_now & 0x00FFFFFF))
        return value;
    const SHsv d = to_hsv(value), s0 = to_hsv(seed_default), s1 = to_hsv(seed_now);
    const float limit = how == Follow::Light ? g_theme_colours->light_most :
        how == Follow::Shade                       ? g_theme_colours->shade_most :
                                                     g_theme_colours->tint_most;
    const float light = s0.v > 0.f ? s1.v / s0.v : 1.f;
    SHsv out;
    out.h = s1.h;
    out.s = std::min(d.s * s1.s / std::max(s0.s, g_theme_colours->grey_under), std::max(limit, d.s));
    out.v = std::clamp(d.v * (how == Follow::Light ? light : how == Follow::Shade ? std::sqrt(light) : 1.f), 0.f, 1.f);
    return from_hsv(out, color_get_A(value));
}

bool in_contrast(const STheme& t) { return g_accessibility.contrast && t.contrast.seeds.size(); }

const UITheme::SPalette* palette_in_use(const STheme& t) { return in_contrast(t) ? &t.contrast : t.palette; }

// Of the palette in use, before the player's own.
u32 palette_seed(const STheme& t, const shared_str& name)
{
    if (const UITheme::SPalette* const palette = palette_in_use(t))
    {
        if (const auto it = palette->seeds.find(name); it != palette->seeds.end())
            return it->second;
    }
    const auto it = t.seeds.find(name);
    return it != t.seeds.end() ? it->second : 0xFFFFFFFF;
}

u32 effective_seed(const STheme& t, const shared_str& name)
{
    const auto& overrides = seed_overrides();
    if (const auto it = overrides.find(name); it != overrides.end() && !in_contrast(t))
        return it->second;
    return palette_seed(t, name);
}

// ui_themes.xml: the palettes the player chooses from, each with its seeds and with colours of its own where the seeds do
// not say enough; <contrast> is the one of the high contrast. A module adds its palettes by a patch or by a file
// ui_themes_<name>.xml.
void load_palettes(STheme& t)
{
    t.palettes.clear();
    t.contrast = {};
    const auto read_colors = [](const CUIXml& xml, const XML_NODE node, UITheme::SPalette& palette)
    {
        for (const auto& [kind, into] : {std::pair("seed", &palette.seeds), std::pair("color", &palette.colors)})
        {
            for (int i = 0, colors = xml.GetNodesNum(node, kind); i < colors; ++i)
                (*into)[xml.ReadAttrib(node, kind, i, "name", "")] =
                    UIShape::ParseColor(xml.ReadAttrib(node, kind, i, "value", nullptr), 0xFFFFFFFF);
        }
    };
    const auto read = [&t, &read_colors](CUIXml& xml)
    {
        const XML_NODE root = xml.GetRoot();
        if (const XML_NODE node = xml.NavigateToNode(root, "contrast", 0))
            read_colors(xml, node, t.contrast);
        for (int i = 0, count = xml.GetNodesNum(root, "theme"); i < count; ++i)
        {
            const XML_NODE node = xml.NavigateToNode(root, "theme", i);
            const shared_str name = xml.ReadAttrib(root, "theme", i, "name", "");
            auto it = std::ranges::find(t.palettes, name, &UITheme::SPalette::name);
            UITheme::SPalette& palette = it != t.palettes.end() ? *it : t.palettes.emplace_back();
            palette.name = name;
            palette.title = xml.ReadAttrib(root, "theme", i, "title", name.c_str());
            read_colors(xml, node, palette);
        }
    };
    CUIXml own;
    if (own.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_themes.xml", false))
        read(own);
    FS_FileSet files;
    string_path mask;
    FS.file_list(files, "$game_config$", FS_ListFiles, strconcat(sizeof(mask), mask, UI_PATH, DELIMITER "ui_themes_*.xml"));
    for (const auto& file : files)
    {
        CUIXml more;
        if (more.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, file.name.c_str() + PathParts(file.name).folder.size(), false))
            read(more);
    }
    const auto it = std::ranges::find(t.palettes, chosen_palette(), &UITheme::SPalette::name);
    t.palette = it != t.palettes.end() ? &*it : t.palettes.empty() ? nullptr : &t.palettes.front();
}

void load_theme_file(CUIXml& xml)
{
    STheme& t = theme();
    // Seeds first, then colours - some follow a seed -, then the styles that name them.
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "seed"); i < count; ++i)
    {
        const shared_str name = xml.ReadAttrib("seed", i, "name", "");
        if (name.size())
            t.seeds[name] = UIShape::ParseColor(xml.ReadAttrib("seed", i, "value", nullptr), 0xFFFFFFFF);
    }
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "color"); i < count; ++i)
    {
        const shared_str name = xml.ReadAttrib("color", i, "name", "");
        if (!name.size())
            continue;
        u32 value = UIShape::ParseColor(xml.ReadAttrib("color", i, "value", nullptr), 0xFFFFFFFF);
        if (cpcstr seed = xml.ReadAttrib("color", i, "follow", nullptr))
        {
            if (const auto it = t.seeds.find(seed); it != t.seeds.end())
            {
                cpcstr mode = xml.ReadAttrib("color", i, "mode", "shade");
                const Follow how = !xr_strcmp(mode, "tint") ? Follow::Tint : !xr_strcmp(mode, "light") ? Follow::Light : Follow::Shade;
                value = follow(value, it->second, effective_seed(t, seed), how);
            }
            else
                Msg("! [ui] theme colour [%s] in [%s] follows an unknown seed [%s]", name.c_str(), xml.m_xml_file_name, seed);
        }
        if (const UITheme::SPalette* const palette = palette_in_use(t); palette && (in_contrast(t) || !seed_overrides().size()))
        {
            if (const auto it = palette->colors.find(name); it != palette->colors.end())
                value = it->second;
        }
        t.colors[name] = value;
    }
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "style"); i < count; ++i)
    {
        const shared_str name = xml.ReadAttrib("style", i, "name", "");
        if (!name.size())
            continue;
        SUIShapeSkin skin;
        if (cpcstr base = xml.ReadAttrib("style", i, "base", nullptr))
        {
            if (const auto it = t.skins.find(base); it != t.skins.end())
                skin = it->second;
            else
                Msg("! [ui] theme style [%s] in [%s] names an unknown base [%s]", name.c_str(), xml.m_xml_file_name, base);
        }
        UIShape::ReadSkinNode(xml, "style", i, skin);
        t.skins[name] = skin;
    }
}

shared_str lower(pcstr name)
{
    string_path small;
    xr_strcpy(small, name);
    return xr_strlwr(small);
}

// Which looks stand for the pictures of the game's own windows; written by tools/ui/stock_looks.py.
void load_looks(STheme& t)
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_looks.xml", false))
        return;
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "sheet"); i < count; ++i)
    {
        SSheet& sheet = t.sheets[lower(xml.ReadAttrib("sheet", i, "name", ""))];
        for (pcstr at = xml.ReadAttrib("sheet", i, "checksums", ""); *at;)
        {
            char* end;
            sheet.own.push_back(u32(strtoul(at, &end, 16)));
            if (end == at)
                break;
            at = end;
        }
    }
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "texture"); i < count; ++i)
        t.pictures[lower(xml.ReadAttrib("texture", i, "name", ""))] = {lower(xml.ReadAttrib("texture", i, "sheet", "")),
            xml.ReadAttrib("texture", i, "shape", ""), xml.ReadAttribFlt("texture", i, "x"), xml.ReadAttribFlt("texture", i, "y")};
}

void load_theme()
{
    STheme& t = theme();
    t.loaded = true;
    t.pictures.clear();
    t.sheets.clear();
    load_looks(t);
    load_palettes(t);
    t.skins.clear();
    t.colors.clear();
    t.seeds.clear();

    CUIXml xml;
    if (xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_theme.xml", false))
        load_theme_file(xml);

    // A mod's ui_theme_<name>.xml comes after, in name order: it replaces what it names.
    FS_FileSet files;
    string_path mask;
    FS.file_list(files, "$game_config$", FS_ListFiles,
        strconcat(sizeof(mask), mask, UI_PATH, DELIMITER "ui_theme_*.xml"));
    for (const auto& file : files)
    {
        const pcstr name = file.name.c_str() + PathParts(file.name).folder.size();
        CUIXml modXml;
        if (modXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, name, false))
            load_theme_file(modXml);
    }

    // The console lies under the interface and cannot ask for its colours.
    CConsole::Look& console = CConsole::look;
    UITheme::Color("panel", console.panel);
    UITheme::Color("panel_edge", console.edge);
    UITheme::Color("tooltip_fill", console.tips);
    UITheme::Color("text", console.text);
    UITheme::Color("text_dim", console.text_dim);
    UITheme::Color("text_muted", console.text_muted);
    UITheme::Color("accent", console.accent);
    UITheme::Color("good", console.good);
    UITheme::Color("warn", console.warn);
    UITheme::Color("negative", console.negative);
}

STheme& loaded_theme()
{
    if (!theme().loaded)
        load_theme();
    return theme();
}
} // namespace

const SUIShapeSkin* UITheme::Skin(pcstr name)
{
    if (!name || !name[0])
        return nullptr;
    STheme& t = loaded_theme();
    const auto it = t.skins.find(name);
    return it != t.skins.end() ? &it->second : nullptr;
}

const SUIShapeSkin* UITheme::Picture(pcstr piece)
{
    if (!piece || !piece[0])
        return nullptr;
    STheme& t = loaded_theme();
    const auto it = t.pictures.find(lower(piece));
    if (it == t.pictures.end())
        return nullptr;
    const SPicture& own = it->second;
    TEX_INFO info;
    if (!CUITextureMaster::FindItem(piece, info) || lower(info.file.c_str()) != own.sheet || info.rect.lt.x != own.x ||
        info.rect.lt.y != own.y)
        return nullptr;
    SSheet& sheet = t.sheets[own.sheet];
    if (sheet.state == SSheet::Unknown)
    {
        string_path name, path;
        strconcat(sizeof(name), name, own.sheet.c_str(), ".dds");
        const u32 sum = FS.exist(path, "$game_textures$", name) ? FS.ContentChecksum(path) : 0;
        sheet.state = std::find(sheet.own.begin(), sheet.own.end(), sum) != sheet.own.end() ? SSheet::Own : SSheet::Other;
    }
    return sheet.state == SSheet::Own ? Skin(own.style.c_str()) : nullptr;
}

bool UITheme::Color(pcstr name, u32& color)
{
    if (!name || !name[0])
        return false;
    STheme& t = loaded_theme();
    const auto it = t.colors.find(name);
    if (it == t.colors.end())
        return false;
    color = it->second;
    return true;
}

void UITheme::Reset()
{
    theme().loaded = false;
    UICanvas::Restyle();
}

const xr_vector<UITheme::SPalette>& UITheme::Palettes() { return loaded_theme().palettes; }

shared_str UITheme::Palette()
{
    const SPalette* palette = loaded_theme().palette;
    return palette ? palette->name : shared_str();
}

shared_str UITheme::ChosenPalette() { return chosen_palette().size() ? chosen_palette() : Palette(); }

void UITheme::ChoosePalette(pcstr name)
{
    if (chosen_palette() == name)
        return;
    chosen_palette() = name;
    Reset();
}

bool UITheme::DefaultSeed(pcstr name, u32& color)
{
    STheme& t = loaded_theme();
    if (!name || !t.seeds.count(name))
        return false;
    color = palette_seed(t, name);
    return true;
}

bool UITheme::Seed(pcstr name, u32& color)
{
    if (!DefaultSeed(name, color))
        return false;
    if (const auto it = seed_overrides().find(name); it != seed_overrides().end())
        color = it->second;
    return true;
}

bool UITheme::SeedChosen(pcstr name) { return name && seed_overrides().count(name); }

void UITheme::SetSeed(pcstr name, u32 color)
{
    if (!name || !name[0])
        return;
    color |= 0xFF000000;
    auto& overrides = seed_overrides();
    if (const auto it = overrides.find(name); it != overrides.end() && it->second == color)
        return;
    overrides[name] = color;
    Reset();
}

void UITheme::ResetSeed(pcstr name)
{
    if (name && seed_overrides().erase(name))
        Reset();
}

// =================================================================================================

bool UIShape::FindKind(pcstr text, SUIShapeStyle::Kind& kind)
{
    for (const auto& [name, k] : kinds)
    {
        if (text && 0 == xr_stricmp(text, name))
        {
            kind = k;
            return true;
        }
    }
    return false;
}

SUIShapeStyle::Kind UIShape::ParseKind(pcstr text, SUIShapeStyle::Kind fallback)
{
    SUIShapeStyle::Kind kind;
    if (FindKind(text, kind))
        return kind;
    if (text)
        Msg("! [ui] unknown shape kind [%s]", text);
    return fallback;
}

u32 UIShape::ParseColor(pcstr text, u32 fallback)
{
    if (!text)
        return fallback;
    if (text[0] == '$')
    {
        // "$name", or "$name#aa": the colour with an alpha of its own
        string64 name;
        xr_strcpy(name, text + 1);
        int alpha = -1;
        if (char* hash = strchr(name, '#'))
        {
            *hash = 0;
            char* end = nullptr;
            const unsigned long a = strtoul(hash + 1, &end, 16);
            if (xr_strlen(hash + 1) == 2 && end && !*end)
                alpha = int(a);
        }
        u32 color;
        if (UITheme::Color(name, color))
            return alpha < 0 ? color : subst_alpha(color, u32(alpha));
        return unknown_color(text, fallback);
    }
    const size_t digits = xr_strlen(text) - 1;
    if (text[0] != '#' || (digits != 6 && digits != 8))
        return unknown_color(text, fallback);
    char* end = nullptr;
    const unsigned long value = strtoul(text + 1, &end, 16);
    if (!end || *end)
        return unknown_color(text, fallback);
    const u32 rgba = digits == 6 ? static_cast<u32>(value) << 8 | 0xff : static_cast<u32>(value);
    return color_rgba(rgba >> 24, (rgba >> 16) & 0xff, (rgba >> 8) & 0xff, rgba & 0xff);
}

u32 UIShape::ReadColor(const CUIXml& xml, pcstr path, pcstr attribute, u32 fallback)
{
    return ParseColor(xml.ReadAttrib(path, 0, attribute, nullptr), fallback);
}

void UIShape::Read(const CUIXml& xml, pcstr path, size_t index, SUIShapeStyle& style)
{
    const SPartial p = read_partial(xml, path, index);
    u32 text{};
    apply(style, text, p, u32(-1));
}

void UIShape::ReadSkinNode(const CUIXml& xml, pcstr path, size_t index, SUIShapeSkin& skin)
{
    // The node's own attributes are normal's, and every state's that does not set them itself.
    const SPartial own = read_partial(xml, path, index);
    apply(skin.looks[SUIShapeSkin::Normal], skin.text[SUIShapeSkin::Normal], own, u32(-1));
    skin.set[SUIShapeSkin::Normal] |= own.mask;
    for (u8 look = SUIShapeSkin::Highlight; look < SUIShapeSkin::Count; ++look)
        apply(skin.looks[look], skin.text[look], own, ~skin.set[look]);

    string512 node;
    for (u8 look = SUIShapeSkin::Highlight; look < SUIShapeSkin::Count; ++look)
    {
        xr_sprintf(node, "%s:%s", path, state_names[look]);
        if (!xml.NavigateToNode(node, index))
            continue;
        const SPartial state = read_partial(xml, node, index);
        apply(skin.looks[look], skin.text[look], state, u32(-1));
        skin.set[look] |= state.mask;
    }
}

std::unique_ptr<SUIShapeSkin> UIShape::ReadSkin(const CUIXml& xml, pcstr path, size_t index)
{
    cpcstr attribute = xml.ReadAttrib(path, index, "shape", nullptr);
    string512 child;
    xr_sprintf(child, "%s:shape", path);
    const bool hasChild = xml.NavigateToNode(child, index) != nullptr;
    if (!attribute && !hasChild)
        return nullptr;

    auto skin = std::make_unique<SUIShapeSkin>();
    cpcstr name = hasChild ? xml.ReadAttrib(child, index, "style", attribute) : attribute;
    if (name)
    {
        if (const SUIShapeSkin* base = UITheme::Skin(name))
            *skin = *base;
        else
            Msg("! [ui] [%s] in [%s] names an unknown shape style [%s]", path, xml.m_xml_file_name, name);
    }
    if (hasChild)
        ReadSkinNode(xml, child, index, *skin);
    return skin;
}

void UIShape::ReadLooks(
    const CUIXml& xml, pcstr path, size_t index, SUIShapeStyle (&looks)[LookCount], u32 (&text)[LookCount], u32 defaultText)
{
    string512 node{};
    xr_sprintf(node, "%s:normal", path);
    Read(xml, node, index, looks[0]);
    text[0] = ParseColor(xml.ReadAttrib(node, index, "text", nullptr), defaultText);
    for (size_t look = 1; look != LookCount; ++look)
    {
        looks[look] = looks[0];
        text[look] = text[0];
        xr_sprintf(node, "%s:%s", path, state_names[look]);
        if (!xml.NavigateToNode(node, index))
            continue;
        Read(xml, node, index, looks[look]);
        text[look] = ParseColor(xml.ReadAttrib(node, index, "text", nullptr), text[look]);
    }
}

namespace
{
struct SScreenShape
{
    float x0, y0, x1, y1;
    float border, radius, soft, margin;
};

// The pixel rectangle and the pixel lengths of a shape on `rect`, or false when it covers none.
bool to_screen(const Frect& rect, const SUIShapeStyle& style, SScreenShape& out)
{
    // Whole pixels: a one-pixel border lands on one row of pixels, not across two.
    out.x0 = std::round(UI().ClientToScreenScaledX(rect.lt.x));
    out.y0 = std::round(UI().ClientToScreenScaledY(rect.lt.y));
    out.x1 = std::round(UI().ClientToScreenScaledX(rect.rb.x));
    out.y1 = std::round(UI().ClientToScreenScaledY(rect.rb.y));
    if (out.x1 <= out.x0 || out.y1 <= out.y0)
        return false;
    // Thicknesses follow the height alone: a 16:9 layout squeezes its x units, not its lines.
    const float unit = UI().ClientToScreenScaledY(1.f);
    out.border = style.border > 0.f ? std::max(1.f, std::round(style.border * unit)) : 0.f;
    out.radius = std::round(style.radius * unit);
    out.soft = std::max(1.f, style.soft * unit);
    // the fade of a soft edge lies outside the rectangle, and so does a pictogram's glow
    // and half the crosses at the edges of a grid
    out.margin = style.kind == Kind::Crosses ? std::ceil(3.f * unit) :
        style.kind >= Kind::Glass            ? 0.f :
                                               std::ceil(out.soft) + 1.f + (style.Pictogram() ? out.border : 0.f);
    return true;
}

// `s` with everything but its place and colour the same for all shapes of the style.
UIShapeQuad shape_quad(const SScreenShape& s, const SUIShapeStyle& style)
{
    const float unit = UI().ClientToScreenScaledY(1.f);
    // mode.y and mode.w: a star's fraction, a box's segment period and gap, a gas mask's badge, what a material asks for
    Fvector4 mode;
    float radius = s.radius, border = s.border;
    auto growth = UIShapeQuad::Growth::Length;
    const float number = 100.f + float(u8(style.kind) - u8(Kind::HueWheel)); // xms_ui_shape.ps counts them from there
    if (style.kind == Kind::Box)
        mode.set(0.f, style.segment > 0.f ? style.segment * unit : 0.f, s.soft, style.gap * unit);
    else if (style.Paint())
        mode.set(number, style.fraction, s.soft, style.gap);
    else if (style.Material())
        mode.set(number, style.grain, (style.kind == Kind::Rail ? style.ends : style.depth) * unit, style.soot);
    else if (style.kind == Kind::Stencil || style.kind == Kind::Torn)
        mode.set(number, float(style.sides), 0.f, 0.f);
    else if (style.kind == Kind::Crosses)
        mode.set(number, style.fraction, 0.f, style.every);
    else if (style.kind == Kind::Ticks)
    {
        // whole pixels, or the ticks beat
        border = std::max(1.f, std::round(style.gap * unit));
        radius = std::max(1.f, std::round((style.segment - style.gap) * unit));
        mode.set(number, style.from, style.every, style.fraction);
        growth = UIShapeQuad::Growth::Ticks;
    }
    else if (style.kind == Kind::Wheel)
        mode.set(number, style.fraction, style.gap * unit, 0.f);
    else if (style.kind == Kind::SectorFrame)
        mode.set(number, style.fraction, 0.f, style.gap);
    else if (style.kind == Kind::RimTicks || style.kind == Kind::Dial)
    {
        radius = style.segment * unit;
        mode.set(number, style.fraction, style.from, style.gap);
        growth = UIShapeQuad::Growth::Number;
    }
    else if (style.kind == Kind::GasMask)
        mode.set(float(style.kind), float(style.badge), s.soft, style.badgeScale);
    else
        mode.set(float(style.kind), style.fraction, s.soft, style.turn);
    return {.x = (s.x0 + s.x1) * 0.5f, .y = (s.y0 + s.y1) * 0.5f, .half_x = (s.x1 - s.x0) * 0.5f,
        .half_y = (s.y1 - s.y0) * 0.5f, .margin = s.margin, .radius = radius, .border = border, .fill = style.fill,
        .line = style.line, .mode = {mode.x, mode.y, mode.z, mode.w},
        .growth = growth};
}

void ensure_created(ui_shader& shader)
{
    if (!shader->inited())
        shader->create("xms_ui_shape", "ui\\ui_xms_material");
}

// The marks lie over the shape, each a shape of its own.
SUIShapeStyle mark_style(const SUIShapeStyle& style)
{
    SUIShapeStyle mark;
    mark.fill = style.markColor;
    return mark;
}

Frect mark_rect(Frect rect, const SUIShapeStyle& style)
{
    const float size = std::max(1.f, std::round(UI().ClientToScreenScaledY(style.markSize < 0.f ? g_shape_sizes->mark : style.markSize)));
    const float across = size / UI().ClientToScreenScaledX(1.f), down = size / UI().ClientToScreenScaledY(1.f);
    switch (style.mark)
    {
    case SUIShapeStyle::Mark::Low: rect.lt.y = rect.rb.y - down; break;
    case SUIShapeStyle::Mark::Top: rect.rb.y = rect.lt.y + down; break;
    case SUIShapeStyle::Mark::Left: rect.rb.x = rect.lt.x + across; break;
    default: break;
    }
    return rect;
}

SUIShapeStyle frame_style(const SUIShapeStyle& style)
{
    SUIShapeStyle frame;
    frame.kind = Kind::Stencil;
    frame.fill = style.frame;
    return frame;
}

Frect frame_rect(Frect rect, const SUIShapeStyle& style)
{
    const float down = style.frameOut;
    const float across = down * UI().ClientToScreenScaledY(1.f) / std::max(UI().ClientToScreenScaledX(1.f), 0.001f);
    return Frect().set(rect.lt.x - across, rect.lt.y - down, rect.rb.x + across, rect.rb.y + down);
}
} // namespace

void UIShape::Draw(ui_shader& shader, const Frect& rect, const SUIShapeStyle& style)
{
    // the shader draws in screen pixels; a 3D surface (pttLIT) has none
    if (!style.Visible() || UI().m_currentPointType != IUIRender::pttTL)
        return;
    ensure_created(shader);

    UIShapeQuad quads[3];
    size_t count = 0;
    const auto put = [&](const Frect& at, const SUIShapeStyle& what)
    {
        if (SScreenShape s; to_screen(at, what, s))
            quads[count++] = shape_quad(s, what);
    };
    if (style.Body())
        put(rect, style);
    if (style.mark != SUIShapeStyle::Mark::None && style.markColor >> 24)
        put(mark_rect(rect, style), mark_style(style));
    if (style.frame >> 24)
        put(frame_rect(rect, style), frame_style(style));
    if (count)
        GEnv.UIRender->DrawShapes(*shader, {quads, count});
}

void UIShape::Draw(const Frect& rect, const SUIShapeStyle& style) { Draw(UI().ShapeShader(), rect, style); }

void UIShape::DrawBatch(const Fvector2& size, const xr_vector<Fvector2>& centres, const xr_vector<u32>* colors,
    const SUIShapeStyle& style)
{
    if (centres.empty() || UI().m_currentPointType != IUIRender::pttTL || (!colors && !style.Body()))
        return;
    ui_shader& shader = UI().ShapeShader();
    ensure_created(shader);

    // One pixel size for all of them: every box is the same shape, only its centre moves.
    SScreenShape s;
    if (!to_screen(Frect().set(0.f, 0.f, size.x, size.y), style, s))
        return;
    UIShapeQuad quad = shape_quad(s, style);

    static xr_vector<UIShapeQuad> quads;
    quads.clear();
    for (size_t i = 0; i < centres.size(); ++i)
    {
        // the corner on a whole pixel, or an odd border would straddle two rows
        quad.x = std::round(UI().ClientToScreenScaledX(centres[i].x) - quad.half_x) + quad.half_x;
        quad.y = std::round(UI().ClientToScreenScaledY(centres[i].y) - quad.half_y) + quad.half_y;
        if (colors)
            quad.fill = (*colors)[i];
        quads.push_back(quad);
    }
    GEnv.UIRender->DrawShapes(*shader, quads);
}

void CUIShape::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    UIShape::Draw(m_shader, rect, style);
    CUIWindow::Draw();
}

CUIShapeScrollView::CUIShapeScrollView() : barWidth(g_shape_sizes->bar) {}

void CUIShapeScrollView::Draw()
{
    CUIScrollView::Draw();

    const float content = m_pad->GetHeight();
    const float visible = GetHeight();
    if (content <= visible + 0.5f)
        return;
    Frect rect;
    GetAbsoluteRect(rect);
    const float kx = UI().ClientToScreenScaledY(1.f) / std::max(UI().ClientToScreenScaledX(1.f), 0.001f);
    const Frect bar = Frect().set(rect.rb.x - barWidth * kx, rect.lt.y, rect.rb.x, rect.rb.y);
    UIShape::Draw(m_shader, bar, track);
    const float top = rect.lt.y + visible * std::max(0.f, -m_pad->GetWndPos().y) / content;
    const float length = std::max(visible * visible / content, g_shape_sizes->thumb_least);
    UIShape::Draw(m_shader, Frect().set(bar.lt.x, top, bar.rb.x, std::min(top + length, rect.rb.y)), thumb);
}

void CUIShapeScrollView::InitLooks(const CUIXml& xml, pcstr path, size_t index)
{
    // Each is a style by its name or what the node itself says.
    const auto look = [&](const pcstr part, SUIShapeStyle& style) {
        string512 node;
        strconcat(node, path, ":", part);
        if (const auto skin = UIShape::ReadSkin(xml, node, index))
            style = skin->looks[SUIShapeSkin::Normal];
        else
            UIShape::Read(xml, node, index, style);
    };
    look("track", track);
    look("thumb", thumb);
    barWidth = xml.ReadAttribFlt(path, index, "bar_width", barWidth);
    // the stock bar keeps the range and is never drawn
    SetScrollBarHidden(true);
}

CUIShapeButton::CUIShapeButton()
{
    // the looks draw the button; a texture never does
    TextureOff();
}

CUIShapeButton::Look CUIShapeButton::CurrentLook() const
{
    if (!IsEnabled())
        return lookDisabled;
    if (GetButtonState() == BUTTON_PUSHED)
        return lookPushed;
    if (checked)
        return lookChecked;
    return CursorOverWindow() || UI().Focus().GetFocused() == this ? lookHighlight : lookNormal;
}

void CUIShapeButton::Draw()
{
    const Look look = CurrentLook();
    Frect rect;
    GetAbsoluteRect(rect);
    UIShape::Draw(m_shader, rect, looks[look]);
    if (textColors[look] >> 24)
        TextItemControl()->SetTextColor(textColors[look]);

    if (icon != SUIShapeStyle::Kind::Box && iconSize > 0.f)
    {
        // the glyph sits where the caption's indent leaves room, in the caption's colour
        SUIShapeStyle glyph;
        glyph.kind = icon;
        glyph.fill = TextItemControl()->GetTextColor();
        glyph.border = g_shape_sizes->icon_line;
        // square on screen: layout x units are narrower than y units in a 16:9 layout
        const float kx = UI().ClientToScreenScaledY(1.f) / std::max(UI().ClientToScreenScaledX(1.f), 0.001f);
        const float inset = (rect.height() - iconSize) * 0.5f;
        const float left = rect.lt.x + inset * kx;
        const float top = rect.lt.y + inset;
        UIShape::Draw(m_shader, Frect().set(left, top, left + iconSize * kx, top + iconSize), glyph);
    }
    CUIButton::Draw();
}

void CUIShapeButton::InitLooks(const CUIXml& xml, pcstr path, size_t index)
{
    UIShape::ReadLooks(xml, path, index, looks, textColors, TextItemControl()->GetTextColor());
    icon = UIShape::ParseKind(xml.ReadAttrib(path, index, "icon", nullptr), SUIShapeStyle::Kind::Box);
    iconSize = xml.ReadAttribFlt(path, index, "icon_size", 0.f);
}

void CUIShapeRow::Draw()
{
    back->style = looks[selected ? CUIShapeButton::lookChecked :
            CursorOverWindow()   ? CUIShapeButton::lookHighlight :
                                   CUIShapeButton::lookNormal];
    CUIWindow::Draw();
}

void CUIShapeRow::InitLooks(const CUIXml& xml, pcstr path, size_t index)
{
    u32 captions[UIShape::LookCount]{};
    UIShape::ReadLooks(xml, path, index, looks, captions, 0);
}
