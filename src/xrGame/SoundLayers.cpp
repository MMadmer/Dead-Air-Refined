// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "SoundLayers.h"

namespace
{
constexpr pcstr CONFIG = "dead_air_x64_sounds.ltx";

constexpr float INDOORS = .2f; // of the sky; under less of it a place is closed
constexpr float ECHO_PAUSE = .3f; // seconds between two answers to one weapon
constexpr float SILENT = .01f;
constexpr float DETUNED = .05f; // no two shots are the same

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
    // Layers last as long as somebody has them; that there are none by a name is known for good.
    struct Known
    {
        std::weak_ptr<const CSoundLayers> layers;
        bool none{};
    };
    static xr_map<shared_str, Known> all;
    Known& known = all[name];
    if (auto layers = known.layers.lock(); layers || known.none)
        return layers;

    string_path path;
    FS.update_path(path, "$game_config$", CONFIG);
    known.none = !FS.exist(path);
    if (known.none)
        return nullptr;
    const CInifile ini(path, true);
    known.none = !ini.section_exist(name);
    if (known.none)
        return nullptr;
    auto layers = std::make_shared<CSoundLayers>();
    layers->load(ini, name);
    known.layers = layers;
    return layers;
}

void CSoundLayers::load(const CInifile& ini, pcstr section)
{
    m_goes = ini.read_if_exists<Fvector2>(section, "goes", m_goes);
    m_indoors = ini.read_if_exists<float>(section, "indoors", 0.f);

    pcstr bus = READ_IF_EXISTS(&ini, r_string, section, "bus", "");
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
            string_path file;
            if (!FS.exist(file, "$game_sounds$", item, ".ogg"))
                continue;
            Recording& recording = layer.recordings.emplace_back();
            // It is the weapon that the world hears, not what is left of it.
            recording.sound.create(item, st_Effect, sg_Undefined);
            recording.sound.set_bus(bus);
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
    if (place.open_sky < INDOORS && psSoundFlags.test(ss_EFX))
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
        if (gain < SILENT || layer.recordings.empty())
            continue;
        if (layer.echo)
        {
            if (Device.fTimeGlobal - echoed < ECHO_PAUSE && Device.fTimeGlobal >= echoed)
                continue;
            echoed = Device.fTimeGlobal;
        }
        const Recording& recording = layer.recordings[layer.takes.next(u32(layer.recordings.size()))];
        Fvector position = at;
        Fvector2 range = layer.range;
        float frequency = ::Random.randF(1.f - DETUNED, 1.f + DETUNED);
        const bool flat = in_hands && layer.echo;
        recording.sound.play_no_feedback(nullptr, (flat ? sm_2D : sm_Point) | (layer.echo ? sm_OpenAir : 0), 0.f,
            &position, nullptr, &frequency, range.y > 0.f ? &range : nullptr, gain, recording.part);
    }
}
