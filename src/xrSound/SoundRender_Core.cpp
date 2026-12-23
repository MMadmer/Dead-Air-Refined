#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"
#include "SoundRender_Target.h"

#include "xrCore/Threading/ScopeLock.hpp"
#include "xrEngine/IGameFont.hpp"

Flags32 psSoundFlags = { ss_EFX };

int psSoundTargets = 256;
float psSoundOcclusionScale = 0.5f;
int psSoundGeomReverb = 1;
float psSoundOcclusionHF = 2000.f;
float psSoundTimeFactor = 1.0f;
float psSoundCull = 0.01f;
float psSoundRolloff = 0.75f;
float psSoundVEffects = 1.0f;
float psSoundVFactor = 1.0f;
float psSoundVMusic = 1.f;
int psSoundCacheSizeMB = 96;
u32 psSoundHeadphones = 0;

CSoundRender_Core* SoundRender = nullptr;

namespace
{
constexpr double ROOM_PERIOD = .2; // seconds between two looks at the room around the listener

// The name of a sound without its extension.
void cut_extension(string_path& to, pcstr name)
{
    xr_strcpy(to, name);
    if (pstr extension = strext(to))
        *extension = 0;
}
} // namespace

CSoundRender_Core::CSoundRender_Core(CSoundManager& parent) : Parent(parent)
{
    m_room.set_identity();
    m_room_aim.set_identity();
}

CSoundRender_Core::~CSoundRender_Core()
{
    bPresent = false;
    for (const auto& voice : m_targets)
        voice->destroy();
    m_targets.clear();
    m_cache.clear();
    m_effects.destroy();
    m_device.close();
    m_catalog.close();
}

void CSoundRender_Core::open(pcstr device, pcstr catalog)
{
    m_catalog.open(catalog);
    m_device_choice = snd_device_id;
    m_headphones = psSoundHeadphones;
    if (m_device.open(device, SoundDevice::Headphones(m_headphones)))
        create_voices(u32(psSoundTargets));
}

void CSoundRender_Core::open_offline(u32 rate, ALCenum channels, SoundDevice::Headphones headphones)
{
    if (m_device.open_offline(rate, channels, headphones))
        create_voices(u32(psSoundTargets));
}

void CSoundRender_Core::create_voices(u32 count)
{
    if (!m_effects.create())
    {
        Log("! SOUND: the device has no room effects");
        m_device.close();
        return;
    }
    m_targets.reserve(count);
    while (m_targets.size() < count)
    {
        auto voice = xr_make_unique<CSoundRender_Target>(m_cache, m_effects);
        if (!voice->create())
        {
            Msg("! SOUND: the device gives %zu voices of %u", m_targets.size(), count);
            break;
        }
        m_targets.push_back(std::move(voice));
    }
    m_timer.Start();
    m_now = 0.;
    bPresent = true;
}

ISoundScene* CSoundRender_Core::create_scene()
{
    return m_scenes.emplace_back(xr_new<CSoundRender_Scene>());
}

void CSoundRender_Core::destroy_scene(ISoundScene*& sound_scene)
{
    std::erase(m_scenes, sound_scene);
    xr_delete(sound_scene);
}

void CSoundRender_Core::stop_emitters()
{
    for (const auto& scene : m_scenes)
        scene->stop_emitters();
}

int CSoundRender_Core::pause_emitters(bool pauseState)
{
    int cnt = 0;
    for (const auto& scene : m_scenes)
        cnt += scene->pause_emitters(pauseState);
    return cnt;
}

void CSoundRender_Core::set_master_volume(float f)
{
    if (bPresent)
        A_CHK(alListenerf(AL_GAIN, f));
}

void CSoundRender_Core::_restart()
{
    m_device_choice = u32(-1);
    env_apply();
}

CSound* CSoundRender_Core::create(pcstr fName, esound_type sound_type, u32 game_type)
{
    CSoundRender_Source* source = bPresent ? i_create_source(fName) : nullptr;
    if (!source)
        return nullptr;

    auto* snd = xr_new<CSound>(source);
    snd->g_type = game_type == sg_SourceType ? source->game_type() : game_type;
    snd->s_type = sound_type;
    return snd;
}

void CSoundRender_Core::attach_tail(CSound& snd, pcstr fName)
{
    CSoundRender_Source* tail = bPresent ? i_create_source(fName) : nullptr;
    if (!tail)
        return;
    const auto place = std::ranges::find(snd.tails, nullptr);
    if (place == std::end(snd.tails))
    {
        Msg("! SOUND: %s has as many sounds after it as it takes, %s is left out", snd.handle->file_name(),
            tail->file_name());
        return;
    }
    *place = tail;
    if (snd.feedback && !snd.own_handle)
        static_cast<CSoundRender_Emitter*>(snd.feedback)->attach(streamer_choice(tail));
}

void CSoundRender_Core::destroy(CSound& S)
{
    if (S.feedback)
        S.feedback->stop(false);
    S.handle = nullptr;
}

CSoundRender_Source* CSoundRender_Core::i_create_source(pcstr name)
{
    // Optional dialogue sounds may omit the sound name.
    if (!name || !*name)
        return nullptr;

    string_path id;
    cut_extension(id, name);
    xr_strlwr(id);
    {
        ScopeLock lock(&m_sources_lock);
        const auto it = m_sources.find(id);
        if (it != m_sources.end())
            return it->second.get();
    }

    auto source = xr_make_unique<CSoundRender_Source>();
    if (!source->load(id, m_catalog))
        return nullptr;
    ScopeLock lock(&m_sources_lock);
    return m_sources.try_emplace(id, std::move(source)).first->second.get();
}

void CSoundRender_Core::refresh_sources()
{
    stop_emitters();
    ScopeLock lock(&voices_lock);
    for (const auto& voice : m_targets)
        voice->settle();
    m_cache.clear();
    for (const auto& [name, source] : m_sources)
        source->load(name.c_str(), m_catalog);
}

void CSoundRender_Core::update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& /*R*/)
{
    update(P, D, N, std::chrono::duration<double>(m_timer.getElapsedTime()).count() - m_now);
}

void CSoundRender_Core::update(const Fvector& P, const Fvector& D, const Fvector& N, double real_dt)
{
    if (!bPresent)
        return;
    m_statistics.Update.Begin();
    m_locked = true;

    m_now += real_dt;
    follow_choice();
    m_catalog.update(m_now);

    if (!m_listener.position.similar(P))
        m_room_stale = true;
    m_listener = { P, D, N };

    // the streamer mode came on: what may no longer play stops before this update
    if (m_streamer_mode != psSoundStreamerMode)
    {
        m_streamer_mode = psSoundStreamerMode;
        if (m_streamer_mode)
            streamer_stop_copyrighted();
    }

    const float dt = float(real_dt);
    m_waiting.clear();
    for (CSoundRender_Scene* scene : m_scenes)
    {
        std::erase_if(scene->get_emitters(), [this, dt](CSoundRender_Emitter* emitter) {
            emitter->update(emitter->bIgnoringTimeFactor ? dt : dt * psSoundTimeFactor, dt);
            if (!emitter->isPlaying())
            {
                xr_delete(emitter);
                return true;
            }
            if (emitter->wants_voice())
                m_waiting.push_back(emitter);
            return false;
        });
    }
    {
        ScopeLock lock(&voices_lock);
        give_voices();
        m_cache.update(u64(psSoundCacheSizeMB) << 20);
    }

    update_room(dt);

    // Events
    for (CSoundRender_Scene* scene : m_scenes)
        scene->update();

    m_locked = false;
    m_statistics.Update.End();
}

// The most important sound chooses first: a voice nothing plays through, else the one of the least important sound that
// is below it.
void CSoundRender_Core::give_voices()
{
    std::ranges::sort(m_waiting, std::ranges::greater(), &CSoundRender_Emitter::priority);
    size_t free = 0;
    for (CSoundRender_Emitter* emitter : m_waiting)
    {
        while (free < m_targets.size() && !m_targets[free]->available())
            ++free;
        CSoundRender_Target* voice = free < m_targets.size() ? m_targets[free].get() : nullptr;
        if (!voice)
        {
            float least = emitter->priority();
            for (const auto& target : m_targets)
                if (target->yields() && target->get_priority() < least)
                {
                    least = target->get_priority();
                    voice = target.get();
                }
            if (!voice)
                return;
            voice->get_emitter()->cancel();
        }
        emitter->target = voice;
        voice->start(emitter);
    }
}

// The device and the headphones the player has chosen in the options.
void CSoundRender_Core::follow_choice()
{
    if (m_device.is_offline() || m_device.busy())
        return;
    if (xr_vector<xr_string> names; m_device.take_names(names))
        Parent.UpdateDevices(names);
    if (m_device_choice != snd_device_id || m_headphones != psSoundHeadphones)
    {
        m_device_choice = snd_device_id;
        m_headphones = psSoundHeadphones;
        m_device.choose(Parent.DeviceName(m_device_choice), SoundDevice::Headphones(m_headphones));
        return;
    }
    m_device.update(m_now);
}

void CSoundRender_Core::update_room(float dt)
{
    if (!psSoundFlags.test(ss_EFX))
        return;

    // The authored zone or, outside one, the room the geometry forms. A zone with the room off (identity, open_space)
    // authors no room either. The room glides toward what is found over a second.
    if (m_room_stale && m_now >= m_next_room)
    {
        m_room_stale = false;
        m_next_room = m_now + ROOM_PERIOD;
        auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene);
        const auto* env = scene ? scene->authored_environment(m_listener.position) : nullptr;
        if (env && (env->Room > -9999.f || !psSoundGeomReverb))
        {
            m_room_aim = *env;
            if (psSoundGeomReverb > 1)
                Msg("* [snd_env] authored '%s'", env->name.c_str());
        }
        else if (!scene || !psSoundGeomReverb ||
            !scene->probe_environment(m_listener.position, m_room_aim, psSoundGeomReverb > 1))
            m_room_aim.set_identity();
    }
    m_room.lerp(m_room, m_room_aim, std::min(dt, 1.f));
}

// What the frame has decided goes to the mixer at once.
void CSoundRender_Core::render()
{
    if (!bPresent)
        return;
    m_locked = true;
    m_statistics.Render.Begin();
    {
        ScopeLock lock(&voices_lock);
        m_device.begin_changes();

        // OpenAL looks along -Z.
        const Fvector& at = m_listener.position;
        const Fvector& ahead = m_listener.ahead;
        const Fvector& up = m_listener.up;
        const ALfloat orientation[] = { ahead.x, ahead.y, -ahead.z, up.x, up.y, -up.z };
        A_CHK(alListener3f(AL_POSITION, at.x, at.y, -at.z));
        A_CHK(alListenerfv(AL_ORIENTATION, orientation));

        if (psSoundFlags.test(ss_EFX))
            m_effects.set_room(m_room);
        else
            m_effects.no_room();

        for (const auto& voice : m_targets)
            voice->render();
        m_device.end_changes();
    }
    m_statistics.Render.End();
    m_locked = false;
}

void CSoundRender_Core::statistic(CSound_stats* dest, CSound_stats_ext* ext)
{
    if (dest)
    {
        *dest = {};
        for (const auto& voice : m_targets)
            dest->_rendered += voice->sounding() ? 1 : 0;
        for (CSoundRender_Scene* scene : m_scenes)
        {
            dest->_simulated += u32(scene->get_emitters().size());
            dest->_events += u32(scene->get_prev_events_count());
        }
    }
    if (!ext)
        return;
    for (CSoundRender_Scene* scene : m_scenes)
        for (const CSoundRender_Emitter* emitter : scene->get_emitters())
        {
            CSound_stats_ext::SItem item{};
            item._3D = !emitter->b2D;
            item._rendered = !!emitter->target;
            item.params = emitter->p_source;
            item.volume = emitter->smooth_volume;
            if (emitter->owner_data)
            {
                item.name = emitter->source()->file_name();
                item.game_object = emitter->owner_data->g_object;
                item.game_type = emitter->owner_data->g_type;
                item.type = emitter->owner_data->s_type;
            }
            ext->append(item);
        }
}

void CSoundRender_Core::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    m_statistics.FrameEnd();
    CSound_stats sndStat;
    statistic(&sndStat, nullptr);
    const SoundCache::Counters cache = samples();
    font.OutNext("*** SOUND:    %2.2fms", m_statistics.Update.result);
    font.OutNext("    RENDER:   %2.2fms", m_statistics.Render.result);
    font.OutNext("Rendered:     %d", sndStat._rendered);
    font.OutNext("Simulated:    %d", sndStat._simulated);
    font.OutNext("Events:       %d", sndStat._events);
    font.OutNext("Decoded:      %d, %d MB", cache.sounds, int(cache.bytes >> 20));
    font.OutNext("    HIT/MISS: %d/%d", cache.hits, cache.misses);
    m_statistics.FrameStart();
}
