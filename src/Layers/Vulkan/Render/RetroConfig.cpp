// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "RetroConfig.h"

#include "xrCore/LocatorAPI_defs.h"
#include "xrCore/xr_ini.h"
#include "xrCore/xr_trims.h"

namespace xray::render::retro
{
namespace
{
constexpr pcstr kModels = "eyes_of_models", kTextures = "sheets_of_textures";

// configs\engine\returned_light.ltx.
struct SheetsInTheDark
{
    float strength, spread;

    void Read(const Tuning::Section& in)
    {
        in(strength, "strength");
        in(spread, "spread");
    }
};
const Tuning::Table<SheetsInTheDark> g_sheets_in_the_dark{"engine_returned_light_sheets"};

// The numbers of a list from its item `first` on; how many of them there are, at most `count`.
u32 numbers(pcstr text, int first, float* out, u32 count)
{
    const int items = _GetItemCount(text);
    u32 read = 0;
    string64 item;
    for (int i = first; i < items && read < count; ++i)
    {
        const pcstr begin = _GetItem(text, i, item);
        char* end;
        const float value = strtof(begin, &end);
        if (end == begin || !std::isfinite(value))
            break;
        out[read++] = value;
    }
    return read;
}

// A name as the lists are searched by: in small letters, with one kind of slash.
xr_string plain(pcstr name)
{
    xr_string out = name;
    for (char& c : out)
        c = c == '/' ? '\\' : char(tolower(u8(c)));
    return out;
}

float number(const CInifile& ini, pcstr section, pcstr key, float otherwise)
{
    float value;
    return ini.line_exist(section, key) && numbers(ini.r_string(section, key), 0, &value, 1) ? value : otherwise;
}

// The colour by the strength.
Fvector light_of(const CInifile& ini, pcstr section, float strength)
{
    float color[3]{1.f, 1.f, 1.f};
    if (ini.line_exist(section, "color") && numbers(ini.r_string(section, "color"), 0, color, 3) != 3)
    {
        Msg("! [retroreflection] [%s] color: three numbers are expected", section);
        std::fill(std::begin(color), std::end(color), 1.f);
    }
    strength = std::max(number(ini, section, "strength", strength), 0.f);
    return {std::max(color[0], 0.f) * strength, std::max(color[1], 0.f) * strength, std::max(color[2], 0.f) * strength};
}

float width_of(const CInifile& ini, pcstr section, float spread)
{
    return lobe_width(std::clamp(number(ini, section, "spread", spread), .1f, 30.f));
}

Config::Eyes read_eyes(const CInifile& ini, pcstr section)
{
    Config::Eyes eyes;
    eyes.section = section;
    eyes.light = light_of(ini, section, g_eyes_in_the_dark->strength);
    eyes.width = width_of(ini, section, g_eyes_in_the_dark->spread);
    eyes.radius = std::clamp(number(ini, section, "radius", g_eyes_in_the_dark->radius), .0005f, .5f);
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        if (!line.first.size() || !line.second.size() || strncmp(line.first.c_str(), "eye_", 4) != 0)
            continue;
        string128 bone;
        _GetItem(line.second.c_str(), 0, bone);
        xr_strlwr(bone);
        float at[6]{0.f, 0.f, 0.f, 0.f, 0.f, 1.f};
        const u32 read = numbers(line.second.c_str(), 1, at, 6);
        const Fvector axis{at[3], at[4], at[5]};
        if (!bone[0] || int(read) != _GetItemCount(line.second.c_str()) - 1 || (read != 0 && read != 3 && read != 6) ||
            axis.square_magnitude() < EPS_L)
        {
            Msg("! [retroreflection] [%s] %s: a bone is expected, with it a place and with that the way the eye looks", section,
                line.first.c_str());
            continue;
        }
        Config::EyePlace& eye = eyes.places.emplace_back();
        eye.bone = bone;
        eye.placed = read != 0;
        eye.place.set(at[0], at[1], at[2]);
        eye.axis.normalize(axis);
    }
    if (eyes.places.empty())
        Msg("! [retroreflection] [%s] has no eye", section);
    return eyes;
}

Config::Sheet read_sheet(const CInifile& ini, pcstr section)
{
    Config::Sheet sheet;
    sheet.section = section;
    sheet.light = light_of(ini, section, g_sheets_in_the_dark->strength);
    sheet.width = width_of(ini, section, g_sheets_in_the_dark->spread);
    sheet.reach = lobe_reach(sheet.width);
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        if (!line.first.size() || !line.second.size() || strncmp(line.first.c_str(), "part_", 5) != 0)
            continue;
        float at[4];
        if (numbers(line.second.c_str(), 0, at, 4) != 4 || at[0] >= at[2] || at[1] >= at[3])
            Msg("! [retroreflection] [%s] %s: the left, the upper, the right and the lower edge are expected", section,
                line.first.c_str());
        else if (sheet.part_count == kParts)
            Msg("! [retroreflection] [%s] has more than %u parts: %s is left out", section, kParts, line.first.c_str());
        else
            sheet.parts[sheet.part_count++].set(at[0], at[1], at[2], at[3]);
    }
    return sheet;
}

// The lines of a list, with the sections they name read by `read` into `kinds`, each once.
template <typename Line, typename Kind, typename Read>
void read_list(const CInifile& ini, pcstr list, xr_vector<Line>& lines, xr_vector<Kind>& kinds, Read&& read)
{
    if (!ini.section_exist(list))
        return;
    for (const CInifile::Item& item : ini.r_section(list).Data)
    {
        if (!item.first.size() || !item.second.size())
            continue;
        string128 section;
        _GetItem(item.second.c_str(), 0, section);
        xr_strlwr(section);
        Line line{plain(item.first.c_str()), 0, 1.f};
        if (xr_strcmp(section, "none") != 0)
        {
            if (!ini.section_exist(section))
            {
                Msg("! [retroreflection] [%s] %s: there is no section '%s'", list, item.first.c_str(), section);
                continue;
            }
            const auto known = std::find_if(kinds.begin(), kinds.end(), [&](const Kind& kind) { return kind.section == section; });
            line.what = u32(known - kinds.begin()) + 1;
            if (known == kinds.end())
                kinds.push_back(read(ini, section));
            float scale;
            if (numbers(item.second.c_str(), 1, &scale, 1) && scale > 0.f)
                line.scale = scale;
        }
        lines.push_back(std::move(line));
    }
    const auto letters = [](const Line& line) {
        return std::count_if(line.mask.begin(), line.mask.end(), [](char c) { return c != '*' && c != '?'; });
    };
    std::stable_sort(lines.begin(), lines.end(), [&](const Line& a, const Line& b) { return letters(a) > letters(b); });
}
} // namespace

Config::Config(const CInifile& ini)
{
    read_list(ini, kModels, m_models, m_eyes, read_eyes);
    read_list(ini, kTextures, m_textures, m_sheets, read_sheet);
}

const Config::Line* Config::find(const xr_vector<Line>& lines, pcstr name)
{
    if (lines.empty() || !name || !*name)
        return nullptr;
    const xr_string wanted = plain(name);
    const auto found = std::find_if(
        lines.begin(), lines.end(), [&](const Line& line) { return PatternMatch(wanted.c_str(), line.mask.c_str()); });
    return found == lines.end() || !found->what ? nullptr : &*found;
}

const Config::Eyes* Config::eyes_of(pcstr model, float& scale) const
{
    const Line* const line = find(m_models, model);
    if (!line)
        return nullptr;
    scale = line->scale;
    return &m_eyes[line->what - 1];
}

u32 Config::sheet_of(pcstr texture) const
{
    const Line* const line = find(m_textures, texture);
    return line ? line->what : 0;
}
} // namespace xray::render::retro
