// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What returns the light of a lamp, as dead_air_x64_retroreflection.ltx tells it (docs/dead-air/MODDING.md, "Eyes and
// signs in the light of a lamp"): the eyes of models by the names of the models, the sheets by the names of the textures.
#pragma once

#include "RetroLight.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <array>

class CInifile;

namespace xray::render::retro
{
class Config
{
public:
    // Where an eye stands in the pose the model rests in.
    struct EyePlace
    {
        xr_string bone;
        bool placed{}; // else it stands where the bone does
        Fvector place{}, axis{0.f, 0.f, 1.f};
    };

    struct Eyes
    {
        xr_string section;
        xr_vector<EyePlace> places;
        Fvector light{};
        float radius{};
        float width{};
    };

    struct Sheet
    {
        xr_string section;
        Fvector light{};
        float width{};
        float reach{}; // lobe_reach
        std::array<Fvector4, kParts> parts{}; // the corner and the opposite one, in the coordinates of the picture
        u32 part_count{}; // none: all of it
    };

    Config() = default;
    explicit Config(const CInifile& ini);

    // The eyes of the model and how much larger it is than the one they were measured on; null where it has none.
    const Eyes* eyes_of(pcstr model, float& scale) const;
    // The number of the texture's sheet and one; 0 where it returns nothing.
    u32 sheet_of(pcstr texture) const;
    const Sheet& sheet(u32 number) const { return m_sheets[number - 1]; }

private:
    // A line of the lists: the mask of the names, the one with the most letters first, and what they are.
    struct Line
    {
        xr_string mask;
        u32 what; // a number and one, 0: nothing
        float scale;
    };

    static const Line* find(const xr_vector<Line>& lines, pcstr name);

    xr_vector<Line> m_models, m_textures;
    xr_vector<Eyes> m_eyes;
    xr_vector<Sheet> m_sheets;
};
} // namespace xray::render::retro
