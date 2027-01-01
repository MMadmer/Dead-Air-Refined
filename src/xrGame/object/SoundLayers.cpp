// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/SoundLayers.h"
#include "xrCore/Tuning.h"

#include <optional>

namespace
{
constexpr pcstr CONFIG = "dead_air_x64_sounds.ltx";

// configs\engine\sound_layers.ltx
struct LayersHeard
{
    float indoors, echo_pause, silent, detuned;

    void Read(const Tuning::Section& in)
    {
        in(indoors, "indoors");
        in(echo_pause, "echo_pause");
        in(silent, "silent");
        in(detuned, "detuned", 0.f, 1.f);
    }
};
const Tuning::Table<LayersHeard> g_layers_heard{"engine_sound_layers"};

struct LayersTable
{
    std::optional<CInifile> ini; // none without the file
    xr_map<shared_str, std::shared_ptr<const CSoundLayers>> asked;
};
std::unique_ptr<LayersTable> g_layers_table;

// 0 up to the first, 1 from the second on.
float rises(const Fvector2& limits, float x)
{
    return x >= limits.y ? 1.f : x <= limits.x ? 0.f : (x - limits.x) / (limits.y - limits.x);
}
} // namespace

CSoundLayers::Place::Place(const Fvector& at)
    : distance(GEnv.Sound->listener_position().distance_to(at)),
      open_sky(DefaultSoundScene ? DefaultSoundScene->open_sky(at) : 1.f)
{
}

std::shared_ptr<const CSoundLayers> CSoundLayers::get(pcstr name)
{
    if (!g_layers_table)
    {
        g_layers_table = std::make_unique<LayersTable>();
        string_path path;
        FS.update_path(path, "$game_config$", CONFIG);
        if (FS.exist(path))
            g_layers_table->ini.emplace(path, true);
    }
    const auto& ini = g_layers_table->ini;
    const auto [known, first] = g_layers_table->asked.try_emplace(name);
    if (first && ini && ini->section_exist(name))
    {
        auto layers = std::make_shared<CSoundLayers>();
        layers->load(*ini, name);
        known->second = std::move(layers);
    }
    return known->second;
}

void CSoundLayers::forget() { g_layers_table.reset(); }

void CSoundLayers::load(const CInifile& ini, pcstr section)
{
    m_goes = ini.read_if_exists<Fvector2>(section, "goes", m_goes);
    m_indoors = ini.read_if_exists<float>(section, "indoors", 0.f);

    pcstr rule = READ_IF_EXISTS(&ini, r_string, section, "rule", "");
    pcstr names = READ_IF_EXISTS(&ini, r_string, section, "layers", "");
    string256 name;
    for (int i = 0, count = _GetItemCount(names); i < count; ++i)
    {
        _GetItem(names, i, name);
        if (!name[0] || !ini.section_exist(name))
        {
            Msg("! [sound] [%s] of %s names a layer that is not there: '%s'", section, CONFIG, name);
            continue;
        }
        Layer& layer = m_layers.emplace_back();
        layer.comes = ini.read_if_exists<Fvector2>(name, "comes", layer.comes);
        layer.goes = ini.read_if_exists<Fvector2>(name, "goes", layer.goes);
        layer.range = ini.read_if_exists<Fvector2>(name, "range", layer.range);
        layer.instead_of = ini.read_if_exists<Fvector2>(name, "instead_of", layer.instead_of);
        layer.gain = ini.read_if_exists<float>(name, "volume", layer.gain);
        layer.echo = ini.read_if_exists<bool>(name, "echo", layer.echo);

        string32 line;
        for (int k = 1; xr_sprintf(line, "recording_%d", k), ini.line_exist(name, line); ++k)
        {
            string256 item;
            pcstr value = ini.r_string(name, line);
            _GetItem(value, 0, item);
            if (!GEnv.Sound->exists(item))
                continue;
            Recording& recording = layer.recordings.emplace_back();
            // It is the weapon that the world hears, not what is left of it.
            recording.sound.create(item, st_Effect, sg_Undefined);
            recording.sound.set_rule(rule);
            if (_GetItemCount(value) > 1)
                recording.part.from = float(atof(_GetItem(value, 1, item)));
            if (_GetItemCount(value) > 2)
                recording.part.length = float(atof(_GetItem(value, 2, item)));
        }
    }
}

CSoundLayers::Own CSoundLayers::own(const Place& place) const
{
    Own own{ .gain = 1.f - rises(m_goes, place.distance) };
    // What an open place has answered to the recording is not heard in a closed one: that has an answer of its own.
    if (place.open_sky < g_layers_heard->indoors && psSoundFlags.test(ss_EFX))
        own.part.length = m_indoors;
    return own;
}

void CSoundLayers::play(const Place& place, const Fvector& at, bool in_hands, float length, float& echoed) const
{
    for (const Layer& layer : m_layers)
    {
        float gain = layer.gain * rises(layer.comes, place.distance) * (1.f - rises(layer.goes, place.distance));
        if (layer.echo)
            gain *= place.open_sky * (1.f - rises(layer.instead_of, length));
        if (gain < g_layers_heard->silent || layer.recordings.empty())
            continue;
        if (layer.echo)
        {
            if (Device.fTimeGlobal - echoed < g_layers_heard->echo_pause && Device.fTimeGlobal >= echoed)
                continue;
            echoed = Device.fTimeGlobal;
        }
        const Recording& recording = layer.recordings[layer.takes.next(u32(layer.recordings.size()))];
        Fvector position = at;
        Fvector2 range = layer.range;
        const float detuned = g_layers_heard->detuned;
        float frequency = ::Random.randF(1.f - detuned, 1.f + detuned);
        const bool flat = in_hands && layer.echo;
        recording.sound.play_no_feedback(nullptr, (flat ? sm_2D : sm_Point) | (layer.echo ? sm_OpenAir : 0), 0.f,
            &position, nullptr, &frequency, range.y > 0.f ? &range : nullptr, gain, recording.part);
    }
}
