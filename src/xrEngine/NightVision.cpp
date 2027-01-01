// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "NightVision.h"

#include "xrPhoto/Look.h"
#include "xrCore/Text/PathParts.h"
#include "xrCore/Tuning.h"

CNightVision g_night_vision;

namespace
{
constexpr pcstr config_file = "dead_air_x64_night_vision.ltx";
constexpr pcstr config_mask = "night_vision_*.ltx";
constexpr pcstr interference_section = "interference";

struct NightVisionEases
{
    float on, off, disturbed, lowest;

    void Read(const Tuning::Section& in)
    {
        in(on, "on", EPS);
        in(off, "off", EPS);
        in(disturbed, "disturbed", EPS);
        in(lowest, "lowest");
    }
};
const Tuning::Table<NightVisionEases> g_night_vision_eases{"engine_night_vision"};

// A device whose section in the table of the devices says nothing of these.
struct SilentNightVision
{
    CNightVision::SLook look;

    void Read(const Tuning::Section& in)
    {
        in(look.gain, "gain");
        in(look.limit, "limit");
        in(look.noise, "noise");
        in(look.vignette, "vignette");
        in(look.halo, "halo");
    }
};
const Tuning::Table<SilentNightVision> g_silent_night_vision{"engine_night_vision_silent"};

xr_string effect_key(pcstr effect)
{
    xr_string name(PathParts(effect).name);
    xr_strlwr(name);
    return name;
}

// The share of the way to a value this frame covers, by the time the way takes.
float ease(float seconds) { return 1.f - std::exp(-Device.fTimeDelta * 3.f / seconds); }
} // namespace

void CNightVision::Read(const CInifile& ini)
{
    for (const auto& section : ini.sections())
    {
        const pcstr name = section->Name.c_str();
        if (0 == xr_stricmp(name, interference_section))
        {
            for (const auto& [effect, strength] : section->Data)
                if (effect.size() && strength.size())
                    m_interference[effect_key(effect.c_str())] = clampr(float(atof(strength.c_str())), 0.f, 1.f);
            continue;
        }

        // A later file may say only what it changes of a device.
        SLook& look = m_looks.try_emplace(effect_key(name), g_silent_night_vision->look).first->second;
        ini.read_if_exists(look.gain, name, "gain");
        ini.read_if_exists(look.tint, name, "tint");
        ini.read_if_exists(look.colour, name, "colour");
        ini.read_if_exists(look.limit, name, "limit");
        ini.read_if_exists(look.noise, name, "noise");
        ini.read_if_exists(look.vignette, name, "vignette");
        ini.read_if_exists(look.halo, name, "halo");
        ini.read_if_exists(look.disturbance, name, "disturbance");
        clamp(look.gain, 1.f, 16.f);
        clamp(look.colour, 0.f, 1.f);
        clamp(look.limit, 0.1f, 4.f);
        look.tint.mul(1.f / std::max(look.tint.x * 0.299f + look.tint.y * 0.587f + look.tint.z * 0.114f, 0.05f));
    }
}

void CNightVision::Load()
{
    m_loaded = true;

    string_path path;
    FS.update_path(path, "$game_config$", config_file);
    if (FS.exist(path))
        Read(CInifile(path, TRUE));

    FS_FileSet files;
    FS.file_list(files, "$game_config$", FS_ListFiles | FS_RootOnly, config_mask);
    for (const auto& file : files)
    {
        FS.update_path(path, "$game_config$", file.name.c_str());
        Read(CInifile(path, TRUE));
    }
}

const CNightVision::SLook* CNightVision::Find(pcstr effect)
{
    if (!m_loaded)
        Load();
    const auto it = m_looks.find(effect_key(effect));
    return it != m_looks.end() ? &it->second : nullptr;
}

float CNightVision::Interference(pcstr effect)
{
    if (!m_loaded)
        Load();
    const auto it = m_interference.find(effect_key(effect));
    return it != m_interference.end() ? it->second : 0.f;
}

void CNightVision::Wear(const SLook& look, float factor)
{
    if (m_worn_frame == Device.dwFrame && factor <= m_worn_factor)
        return;
    m_worn = look;
    m_worn_factor = clampr(factor, 0.f, 1.f);
    m_worn_frame = Device.dwFrame;
}

void CNightVision::Disturb(float strength)
{
    m_disturbed = m_disturbed_frame == Device.dwFrame ? std::max(m_disturbed, strength) : strength;
    m_disturbed_frame = Device.dwFrame;
}

const CNightVision::SState& CNightVision::Current()
{
    // The camera of the photo mode is not the player's eye.
    static const SState none;
    if (photo::g_look.on)
        return none;
    // Nobody asks while the game is paused: the picture stays as it stands.
    if (m_state_frame == Device.dwFrame || Device.Paused())
        return m_state;
    m_state_frame = Device.dwFrame;

    const bool worn = m_worn_frame && m_worn_frame + 1 >= Device.dwFrame;
    const float level = worn ? m_worn_factor : 0.f;
    if (worn)
        m_state.look = m_worn;
    m_state.level += (level - m_state.level) * ease(level > m_state.level ? g_night_vision_eases->on : g_night_vision_eases->off);
    if (m_state.level < g_night_vision_eases->lowest)
        m_state.level = 0.f;

    const float disturbed = m_disturbed_frame && m_disturbed_frame + 1 >= Device.dwFrame ? m_disturbed : 0.f;
    m_state.disturbance += (disturbed * m_state.look.disturbance - m_state.disturbance) * ease(g_night_vision_eases->disturbed);
    m_state.gain = std::pow(m_state.look.gain, m_state.level);
    return m_state;
}
