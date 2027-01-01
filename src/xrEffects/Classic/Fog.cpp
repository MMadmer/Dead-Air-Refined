// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Fog.h"

#include "xrCore/_quaternion.h"
#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"

#include <cmath>
#include <format>
#include <iterator>

namespace effects::classic
{
namespace
{
// Profiles speak of a grid of these cells whatever the box is, its y downwards, and of steps: two units of time each, one a
// frame of the games they were made for.
constexpr Fvector cells_of_profile{64, 96, 64};
constexpr float frames = 60, units = 2 * frames;

// How a profile becomes an effect, and what stands for a line it does not have (configs\engine\fog_boxes.ltx).
struct FogBoxes
{
    float cells, least_cell, tick, margin, swirl, absorbs;
    Ivector2 cells_of_side;

    void Read(const Tuning::Section& in)
    {
        in(cells, "cells", 1.f);
        in(least_cell, "least_cell", EPS);
        in(cells_of_side, "cells_of_side", 4, 256);
        in(tick, "tick", 0.001f);
        in(margin, "margin");
        in(swirl, "swirl");
        in(absorbs, "absorbs");
    }
};
const Tuning::Table<FogBoxes> g_fog_boxes{"engine_fog_boxes"};

struct FogUnsaid
{
    float decay, confinement, hemi, radius, period;

    void Read(const Tuning::Section& in)
    {
        in(decay, "Decay");
        in(confinement, "ConfinementScale");
        in(hemi, "Hemi");
        in(radius, "Radius");
        in(period, "DraughtPeriod");
    }
};
const Tuning::Table<FogUnsaid> g_fog_unsaid{"engine_fog_boxes_unsaid"};

std::string text(const float number) { return std::format("{}", std::isfinite(number) ? number : 0.f); }
std::string text(const Fvector& v) { return std::format("({}, {}, {})", text(v.x), text(v.y), text(v.z)); }

Fvector size_of(const Fmatrix& box)
{
    const auto side = [](const Fvector& axis) { return std::max(axis.magnitude(), 0.1f); };
    return {side(box.i), side(box.j), side(box.k)};
}
Fvector by_axes(const Fvector& a, const Fvector& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

struct Reader
{
    const CInifile& profile;
    pcstr section;

    float number(const pcstr key, const float otherwise) const
    {
        const float read = profile.line_exist(section, key) ? profile.r_float(section, key) : otherwise;
        return std::isfinite(read) ? read : otherwise;
    }
    bool holds(const pcstr key) const { return profile.line_exist(section, key) && profile.r_bool(section, key); }
};
} // namespace

Fmatrix place_of_fog(const Fmatrix& box)
{
    const Fvector size = size_of(box);
    Fmatrix place = box;
    place.i.div(size.x);
    place.j.div(size.y);
    place.k.div(size.z);
    return place;
}

std::string written_fog(const CInifile& profile, const Fmatrix& box, const std::span<const Fmatrix> solids)
{
    const FogBoxes& rules = *g_fog_boxes;
    const Fvector size = size_of(box);
    const Fvector old_cell{size.x / cells_of_profile.x, size.y / cells_of_profile.y, size.z / cells_of_profile.z};
    Fmatrix to_own;
    to_own.invert(place_of_fog(box));

    const float cell = std::max(std::cbrt(size.x * size.y * size.z / rules.cells), rules.least_cell);
    const auto count = [&](const float side) { return std::clamp(int(std::lround(side / cell / 4)) * 4, rules.cells_of_side.x, rules.cells_of_side.y); };
    const int across = count(size.x), high = count(size.y), deep = count(size.z);

    std::string all = "use \"library/fluids.effect\"\neffect fog {\n";
    const auto line = [&all]<typename... T>(const std::format_string<T...> form, T&&... what) {
        std::format_to(std::back_inserter(all), form, std::forward<T>(what)...);
        all += '\n';
    };
    const Reader volume{profile, "volume"};
    const float decay = std::clamp(volume.number("Decay", g_fog_unsaid->decay), 0.01f, 1.f);

    line("tick = {} margin = {}", text(rules.tick), text(size.magnitude() * rules.margin));
    line("grid gas_far like fog_far {{ cells = ({}, {}, {}) extent = {} }}", across / 2, high / 2, deep / 2, text(size));
    line("grid gas like fog {{");
    line("    cells = ({}, {}, {}) extent = {}", across, high, deep, text(size));
    line("    emitter.spawn {{");
    line("        emitter.swirl = {}", text(volume.number("ConfinementScale", g_fog_unsaid->confinement) * rules.swirl));
    line("        emitter.smoke_fades = {}", text(-std::log(decay) * frames));
    line("        emitter.weigh = {}", text(-volume.number("GravityBuoyancy", 0) * frames * units * old_cell.y));
    line("    }}");

    if (!solids.empty())
    {
        line("    cell.spawn {{");
        for (const Fmatrix& solid : solids)
        {
            Fmatrix own;
            own.mul_43(to_own, place_of_fog(solid));
            Fquaternion turned;
            turned.set(own);
            line("        solid_box(center = {}, size = {}, turned = quat({}, {}, {}, {}))", text(own.c), text(size_of(solid)), text(turned.x), text(turned.y),
                text(turned.z), text(turned.w));
        }
        line("    }}");
    }

    line("    stage feed {{");
    const u32 sources = profile.r_u32("volume", "EmittersNum");
    for (u32 i = 0; i < sources; ++i)
    {
        const std::string section = std::format("emitter{:02}", i);
        const Reader source{profile, section.c_str()};
        Fvector at;
        if (profile.line_exist(section.c_str(), "Position"))
        {
            at = profile.r_fvector3(section.c_str(), "Position");
            at = {(at.x / (cells_of_profile.x - 1) - 0.5f) * size.x, (0.5f - at.y / (cells_of_profile.y - 1)) * size.y,
                (at.z / (cells_of_profile.z - 1) - 0.5f) * size.z};
        }
        else
            to_own.transform_tiny(at, profile.r_fvector3(section.c_str(), "WorldPosition"));

        const bool pours = source.holds("ApplyDensity"), drives = source.holds("ApplyImpulse");
        if (!pours && !drives)
            continue;
        // The larger the number, the narrower the bell; what the old cells smeared of it is left to these.
        const float narrow = std::max(source.number("Radius", g_fog_unsaid->radius), 0.01f);
        Fvector push = by_axes(profile.r_fvector3(section.c_str(), "FlowDirection"), old_cell).mul(source.number("FlowSpeed", 0) * units);
        push.y = -push.y;
        std::string sways;
        if (0 == xr_stricmp(profile.r_string(section.c_str(), "Type"), "SimpleDraught"))
            sways = std::format(", sways = {}, period = {}, phase = {}", text(source.number("DraughtAmp", 0)), text(std::max(source.number("DraughtPeriod", g_fog_unsaid->period), 0.0001f)),
                text(source.number("DraughtPhase", 0)));
        line("        fog_pours(center = {}, size = {}, smoke = {}, push = {}, drives = {}{})", text(at), text(Fvector(old_cell).div(narrow * 2)),
            text(pours ? source.number("Density", 0) : -1.f), text(push), drives ? 1 : 0, sways);
    }
    line("    }}");
    line("    volume {{ by = show_fog absorbs = {} albedo = {} }}", text(rules.absorbs / std::max({old_cell.x, old_cell.y, old_cell.z})),
        text(std::clamp(0.5f + 0.5f * volume.number("Hemi", g_fog_unsaid->hemi), 0.f, 1.f)));
    line("}}");
    all += "}\n";
    return all;
}
} // namespace effects::classic
