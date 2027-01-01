// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/GroundPrints.h"

#include "xrCore/Text/Scan.h"
#include "xrCore/Tuning.h"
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

std::optional<Softness> softness_of(pcstr words, float slump, float deepest)
{
    Softness softness{0.f, 0.f, slump};
    if (!xr_stricmp(words, "none"))
        return softness;
    if (scan(words, softness.dry, " ,", softness.soaked, " ,", softness.slump) < 2)
        return {};
    softness.dry = clampr(softness.dry, 0.f, deepest);
    softness.soaked = clampr(softness.soaked, 0.f, deepest);
    softness.slump = clampr(softness.slump, 0.f, 1.f);
    return softness;
}

struct GivingGround
{
    size_t most;
    float mans_pressure, packs, slump, slump_wet, deepest, frozen_at;
    Fvector2 press;
    xr_vector<std::pair<xr_string, Softness>> soils;
    void Read(const Tuning::Section& in)
    {
        u32 prints{};
        in(prints, "most", 1u, 1000000u);
        most = prints;
        in(mans_pressure, "mans_pressure", 1.f);
        in(packs, "packs", 0.01f);
        in(press, "press", 0.f, 100.f);
        in(slump, "slump", 0.f, 1.f);
        in(slump_wet, "slump_wet", 0.f, 1.f);
        in(deepest, "deepest", 0.f);
        in(frozen_at, "frozen_at", -100.f, -0.001f);
        const Tuning::Section materials = in.beside("engine_ground_prints_soils");
        materials.each([&](const pcstr material, const pcstr words)
        {
            if (const std::optional<Softness> softness = softness_of(words, slump, deepest))
                return void(soils.emplace_back(material, *softness));
            std::array<float, 2> depths{}; // names the line
            materials(depths, material);
        });
    }
};
const Tuning::Table<GivingGround> g_giving_ground{"engine_ground_prints"};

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

float usual_slump() { return g_giving_ground->slump; }

std::optional<Softness> Softness::read(pcstr words)
{
    return softness_of(words, usual_slump(), g_giving_ground->deepest);
}

Softnesses::Softnesses()
{
    for (const auto& [material, softness] : g_giving_ground->soils)
        m_rows.push_back({material.c_str(), softness});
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
    const GivingGround& law = *g_giving_ground;
    if (mass <= 0.f || area <= 0.f)
        return law.press.x;
    return clampr(std::pow(mass / (area * law.mans_pressure), law.packs), law.press.x, law.press.y);
}

float thawed(float celsius)
{
    const float frozen_at = g_giving_ground->frozen_at;
    return clampr((celsius - frozen_at) / -frozen_at, 0.f, 1.f);
}

float Print::depth(float soak, float thaw) const { return (dry + (soaked - dry) * clampr(soak, 0.f, 1.f)) * thaw; }

float Print::wall(float soak) const { return slump + (g_giving_ground->slump_wet - slump) * clampr(soak, 0.f, 1.f); }

bool add(const Print& print)
{
    std::lock_guard held(lock);
    if (told.size() >= g_giving_ground->most)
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
