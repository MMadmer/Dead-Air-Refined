// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/GroundPrints.h"

#include "xrCore/Text/Scan.h"
#include "xrCore/xr_ini.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string_view>

namespace env::ground
{
namespace
{
constexpr pcstr section = "ground_prints";
constexpr size_t prints_max = 2048;

// A man of 80 kg on a sole of 29 by 10 cm: the pressure the table is given for, kg/m2.
constexpr float mans_pressure = 2750.f;
// Ground carries more the more it is packed: the depth grows slower than the pressure.
constexpr float packing = 0.6f;
constexpr float press_least = 0.15f, press_most = 2.f;
// Wet ground stands in steep walls.
constexpr float wet_wall = 0.3f;
constexpr float deepest = 0.5f;

struct Default
{
    pcstr material;
    Softness softness;
};
// Dry earth takes next to nothing, dry sand a soft dent, grass holds its soil together. (Mud, swamp, clay and silt are in
// no stock level: names for the levels of mods.)
constexpr Default defaults[]{
    {"default", {0.0015f, 0.035f}},
    {"dirt", {0.0015f, 0.04f}},
    {"earth", {0.0015f, 0.035f}},
    {"earth_death", {0.0015f, 0.035f}},
    {"earth_slide", {0.0015f, 0.035f}},
    {"grass", {0.f, 0.02f, 0.5f}},
    {"sand", {0.018f, 0.014f, 0.8f}},
    {"clay", {0.004f, 0.045f}},
    {"silt", {0.01f, 0.05f}},
    {"mud", {0.02f, 0.06f}},
    {"swamp", {0.035f, 0.06f}},
};

std::string_view leaf_of(pcstr material)
{
    const std::string_view name = material ? material : "";
    const size_t folder = name.find_last_of("\\/");
    return folder == std::string_view::npos ? name : name.substr(folder + 1);
}

bool same(const std::string& name, std::string_view leaf)
{
    return name.size() == leaf.size() && !xr_strnicmp(name.c_str(), leaf.data(), leaf.size());
}

std::mutex lock;
xr_vector<Print> told, published;
} // namespace

std::optional<Softness> Softness::read(pcstr words)
{
    if (!xr_stricmp(words, "none"))
        return Softness{};
    Softness softness;
    if (scan(words, softness.dry, " ,", softness.soaked, " ,", softness.slump) < 2)
        return {};
    softness.dry = clampr(softness.dry, 0.f, deepest);
    softness.soaked = clampr(softness.soaked, 0.f, deepest);
    softness.slump = clampr(softness.slump, 0.f, 1.f);
    return softness;
}

Softnesses::Softnesses()
{
    for (const auto& [material, softness] : defaults)
        m_rows.push_back({material, softness});
}

void Softnesses::set(pcstr material, const Softness& softness)
{
    const std::string_view leaf = leaf_of(material);
    const auto known = std::find_if(m_rows.begin(), m_rows.end(), [&](const Row& row) { return same(row.material, leaf); });
    if (known != m_rows.end())
        known->softness = softness;
    else
        m_rows.push_back({std::string(leaf), softness});
}

void Softnesses::read(const CInifile& config)
{
    if (!config.section_exist(section))
        return;
    for (const CInifile::Item& row : config.r_section(section).Data)
    {
        if (!row.first.size())
            continue;
        if (const std::optional<Softness> softness = Softness::read(row.second.size() ? row.second.c_str() : ""))
            set(row.first.c_str(), *softness);
        else
            Msg("! [prints] [%s] %s: '<dry>, <soaked>[, <slump>]' or 'none' is expected", section, row.first.c_str());
    }
}

Softness Softnesses::of(pcstr material) const
{
    const std::string_view leaf = leaf_of(material);
    const auto known = std::find_if(m_rows.begin(), m_rows.end(), [&](const Row& row) { return same(row.material, leaf); });
    return known != m_rows.end() ? known->softness : Softness{};
}

float press_of(float mass, float area)
{
    if (mass <= 0.f || area <= 0.f)
        return press_least;
    return clampr(std::pow(mass / (area * mans_pressure), packing), press_least, press_most);
}

float thawed(float celsius) { return clampr((celsius + 3.f) / 3.f, 0.f, 1.f); }

float Print::depth(float soak, float thaw) const { return (dry + (soaked - dry) * clampr(soak, 0.f, 1.f)) * thaw; }

float Print::wall(float soak) const { return slump + (wet_wall - slump) * clampr(soak, 0.f, 1.f); }

bool add(const Print& print)
{
    std::lock_guard held(lock);
    if (told.size() >= prints_max)
        return false;
    told.push_back(print);
    return true;
}

const xr_vector<Print>& prints() { return published; }

void publish()
{
    std::lock_guard held(lock);
    published.swap(told);
    told.clear();
}

void forget()
{
    std::lock_guard held(lock);
    told.clear();
    published.clear();
}
} // namespace env::ground
