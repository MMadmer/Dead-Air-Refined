#include "stdafx.h"

#include "SoundEvent.h"
#include "SoundNames.h"
#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrEngine/IGameFont.hpp"

#include <numeric>

Flags32 psSoundFlags = { ss_EFX };

int psSoundTargets = 256;
float psSoundOcclusionScale = 0.5f;
int psSoundGeomReverb = 1;
float psSoundOcclusionHF = 2000.f;
float psSoundTimeFactor = 1.0f;
float psSoundCull = 0.01f;
float psSoundVEffects = 1.0f;
float psSoundVFactor = 1.0f;
float psSoundVMusic = 1.f;
int psSoundCacheSizeMB = 96;
u32 psSoundHeadphones = 0;

CSoundRender_Core* SoundRender = nullptr;

namespace
{
constexpr double ZONE_PERIOD = .2; // seconds between two looks at the zone the listener is in

// Looks for the ways of sounds in one update: of those that have looked before, and of new ones those that try many
// ways at once - the others go on as if they had looked before.
constexpr size_t LOOKS = 40, LOOKS_KEPT = 16, THOROUGH = 24;
constexpr size_t LOOKS_OF_A_TASK = 4;

constexpr float BUS_SILENT = -70.f; // LUFS: a quieter bus is not worth a line

// The game's name of a sound, whatever extension it is asked for with.
xr_string id_of(pcstr name)
{
    string_path id;
    xr_strcpy(id, name);
    if (pstr extension = strext(id))
        *extension = 0;
    return SoundNames::normal(id);
}
} // namespace

CSoundRender_Core::CSoundRender_Core(CSoundManager& parent) : Parent(parent), m_mixer(parent.Mix()) {}

CSoundRender_Core::~CSoundRender_Core()
{
    bPresent = false;
    m_mixer.close();
    m_catalog.close();
}

void CSoundRender_Core::open(pcstr device, pcstr catalog)
{
    if (catalog)
        m_catalog.open(catalog);
    m_device_choice = snd_device_id;
    m_headphones = psSoundHeadphones;
    bPresent = opened(m_mixer.open(device, SoundDevice::Headphones(m_headphones)));
}

void CSoundRender_Core::open_offline(u32 rate, u32 speakers) { bPresent = opened(m_mixer.open_offline(rate, speakers)); }

bool CSoundRender_Core::opened(bool device)
{
    m_free_places.resize(m_voices.size());
    std::iota(m_free_places.rbegin(), m_free_places.rend(), 0u);
    m_now = m_mixer.now();
    return device;
}

ISoundScene* CSoundRender_Core::create_scene()
{
    return m_scenes.emplace_back(xr_new<CSoundRender_Scene>());
}

void CSoundRender_Core::destroy_scene(ISoundScene*& sound_scene)
{
    ScopeLock lock(&m_update_lock);
    std::erase(m_scenes, sound_scene);
    xr_delete(sound_scene);
    publish();
}

// The mixer hears of what stops and of what stands still at once: a level that loads gives out no frame.
void CSoundRender_Core::stop_emitters()
{
    ScopeLock lock(&m_update_lock);
    for (CSoundRender_Scene* scene : m_scenes)
    {
        scene->stop_emitters();
        for (CSoundRender_Emitter* emitter : scene->get_emitters())
            take_voice(*emitter);
    }
    publish();
}

int CSoundRender_Core::pause_emitters(bool pauseState)
{
    ScopeLock lock(&m_update_lock);
    int cnt = 0;
    for (CSoundRender_Scene* scene : m_scenes)
    {
        cnt += scene->pause_emitters(pauseState);
        for (CSoundRender_Emitter* emitter : scene->get_emitters())
            if (emitter->has_voice() && emitter->isPlaying())
                emitter->tell_held();
    }
    m_pauses += pauseState ? 1 : -1;
    m_music_pauses = std::min(m_music_pauses, m_pauses);
    publish();
    return cnt;
}

void CSoundRender_Core::_restart()
{
    m_device_choice = u32(-1);
    env_apply();
}

Fvector CSoundRender_Core::on_listener(const SoundPlace& place) const
{
    const Listener& l = m_listener;
    Fvector ahead = l.ahead, up = l.up;
    if (!place.with_view)
    {
        // Where the body looks, however high or low the eyes do.
        ahead = { l.ahead.x - l.ahead.y * l.up.x, 0.f, l.ahead.z - l.ahead.y * l.up.z };
        ahead.normalize_safe();
        up = { 0.f, 1.f, 0.f };
    }
    Fvector right;
    right.crossproduct(up, ahead);
    return Fvector(l.position).mad(right, place.at.x).mad(up, place.at.y).mad(ahead, place.at.z);
}

u8 CSoundRender_Core::bus(pcstr name) const
{
    if (!name || !*name)
        return SoundMixTable::NONE;
    const u8 bus = mix().find(name);
    if (bus == SoundMixTable::NONE)
        Msg("! SOUND: there is no bus '%s'", name);
    return bus;
}

u8 CSoundRender_Core::rule(pcstr name) const
{
    if (!name || !*name)
        return SoundRules::NONE;
    const u8 rule = rules().find(name);
    if (rule == SoundRules::NONE)
        Msg("! SOUND: there is no rule '%s'", name);
    return rule;
}

pcstr CSoundRender_Core::layers(const CSound& S) const
{
    const auto* source = static_cast<const CSoundRender_Source*>(S.own_handle ? S.own_handle : S.handle);
    return rules().rules()[source->rule(S.rule, u32(S.g_type))].layers.c_str();
}

bool CSoundRender_Core::file_of(pcstr name, string_path& path) const
{
    const auto found = [&path](pcstr sound) {
        return FS.exist(path, "$level$", sound, ".ogg") || FS.exist(path, "$game_sounds$", sound, ".ogg");
    };
    if (found(name))
        return true;
    const xr_string other = rules().instead(name);
    return !other.empty() && found(other.c_str());
}

bool CSoundRender_Core::exists(pcstr name) const
{
    string_path path;
    return file_of(id_of(name).c_str(), path);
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
    CSoundRender_Source* const plays = streamer_choice(tail);
    ScopeLock lock(&m_update_lock);
    auto* emitter = snd.own_handle ? nullptr : static_cast<CSoundRender_Emitter*>(snd.feedback);
    auto place = std::ranges::find(snd.tails, nullptr);
    // A list goes on for as long as somebody adds to it: the one played the longest ago gives its place.
    if (place == snd.tails.end() && emitter && emitter->make_room())
        place = std::shift_left(snd.tails.begin(), snd.tails.end(), 1);
    if (place == snd.tails.end())
    {
        Msg("! SOUND: %s has as many sounds after it as it takes, %s is left out", snd.handle->file_name(),
            tail->file_name());
        return;
    }
    *place = tail;
    if (emitter)
        emitter->attach(plays);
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

    const xr_string id = id_of(name);
    std::unique_lock lock(m_sources_lock);
    for (auto known = m_sources.find(id); known != m_sources.end(); known = m_sources.find(id))
    {
        if (known->second)
            return known->second.get();
        m_source_read.wait(lock);
    }
    m_sources.try_emplace(id);
    lock.unlock();

    auto source = xr_make_unique<CSoundRender_Source>();
    CSoundRender_Source* const read = source->load(id.c_str(), m_catalog) ? source.get() : nullptr;

    lock.lock();
    const auto place = m_sources.find(id);
    if (read)
        place->second = std::move(source);
    else
        m_sources.erase(place);
    lock.unlock();
    m_source_read.notify_all();
    return read;
}

void CSoundRender_Core::listen(const Fvector& P, const Fvector& D, const Fvector& N)
{
    if (!bPresent)
        return;
    float passed;
    {
        ScopeLock lock(&m_update_lock);
        if (!m_listener.position.similar(P))
            m_zone_stale = true;
        m_listener = { P, D, N };
        follow_choice();
        passed = float(std::max(m_now - std::exchange(m_events_at, m_now), 0.));
    }
    SoundEvent::step(passed);
}

void CSoundRender_Core::update()
{
    if (bPresent)
        update(m_mixer.now() - m_now);
}

void CSoundRender_Core::step(const Fvector& P, const Fvector& D, const Fvector& N, double seconds)
{
    listen(P, D, N);
    update(seconds);
}

void CSoundRender_Core::update(double real_dt)
{
    ScopeLock lock(&m_update_lock);
    m_update_timer.Begin();
    m_now += real_dt;
    m_volumes = mix().volumes();
    m_catalog.update(m_now);

    // the streamer mode has changed: what may no longer play stops before this update
    if (std::exchange(m_streamer_mode, psSoundStreamerMode) != psSoundStreamerMode)
    {
        if (m_streamer_mode)
            streamer_stop_copyrighted();
        give_music();
    }

    const float dt = float(real_dt);
    const SoundMixer::Report report = m_mixer.report();
    m_counts = { ._rendered = report.counters.voices };
    m_looks.clear();
    for (CSoundRender_Scene* scene : m_scenes)
        for (CSoundRender_Emitter* emitter : scene->get_emitters())
        {
            const SoundMixer::Stood stood =
                emitter->has_voice() ? report.stood[emitter->place] : SoundMixer::Stood{};
            emitter->update(dt, stood.id == emitter->voice.id ? stood.seconds : 0.f, m_air);
            if (const float late = emitter->lateness(); late >= 1.f)
                m_looks.push_back({ late, emitter });
        }
    if (auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene))
    {
        m_routes.update(scene->geometry(), m_listener.position);
        m_sky.update(scene->geometry(), m_listener.position, dt);
    }
    look_for_ways();
    m_claims.clear();
    for (CSoundRender_Scene* scene : m_scenes)
    {
        std::erase_if(scene->get_emitters(), [this](CSoundRender_Emitter* emitter) {
            emitter->hear();
            if (!emitter->isPlaying())
            {
                part_with(emitter);
                return true;
            }
            if (emitter->wants_voice())
                m_claims.push_back(emitter->claim());
            else
                take_voice(*emitter);
            return false;
        });
        m_counts._simulated += u32(scene->get_emitters().size());
    }
    update_rooms(dt);
    select_voices();
    publish();
    // Who hears a sound may start and stop sounds: the next frame's.
    for (CSoundRender_Scene* scene : m_scenes)
        m_counts._events += u32(scene->update());
    m_update_timer.End();
}

// Every sound that begins looks before it is heard, the others in turns.
void CSoundRender_Core::look_for_ways()
{
    const auto later = [](const Look& a, const Look& b) { return a.lateness > b.lateness; };
    const size_t fresh = size_t(std::ranges::count(m_looks, flt_max, &Look::lateness));
    const size_t count = std::min(m_looks.size(), std::max(fresh + LOOKS_KEPT, LOOKS));
    std::partial_sort(m_looks.begin(), m_looks.begin() + count, m_looks.end(), later);
    m_counts._looks = u32(count);
    xr_parallel_for("sound: ways", TaskRange<size_t>(0, count, LOOKS_OF_A_TASK), [this, fresh](const TaskRange<size_t>& part) {
        for (size_t i = part.begin(); i != part.end(); ++i)
            m_looks[i].emitter->look(i < std::min(fresh, THOROUGH) ? SoundPath::FIRST_TRIES : SoundPath::TRIES);
    });
}

void CSoundRender_Core::select_voices()
{
    const size_t heard = SoundSelection::choose(m_claims, std::min(size_t(psSoundTargets), m_voices.size()));
    // Whoever loses a voice makes room for whoever gets one.
    for (size_t i = heard; i < m_claims.size(); ++i)
    {
        auto& emitter = *static_cast<CSoundRender_Emitter*>(m_claims[i].owner);
        take_voice(emitter);
        emitter.miss();
    }
    const double now = m_mixer.now();
    for (const SoundSelection::Claim& claim : std::span(m_claims).first(heard))
    {
        auto& emitter = *static_cast<CSoundRender_Emitter*>(claim.owner);
        if (emitter.voice_begins())
        {
            if (!emitter.has_voice())
            {
                emitter.place = m_free_places.back();
                m_free_places.pop_back();
                m_voices[emitter.place] = &emitter;
            }
            emitter.begin_voice(++m_last_voice, now, take_over(emitter));
        }
        emitter.tell_voice(m_rooms, m_air);
    }
}

void CSoundRender_Core::take_voice(CSoundRender_Emitter& emitter)
{
    if (!emitter.has_voice())
        return;
    m_voices[emitter.place] = nullptr;
    m_free_places.push_back(std::exchange(emitter.place, CSoundRender_Emitter::NO_PLACE));
}

// The sound is over. What has come to its end is heard to it; what was stopped is heard until the listener learns of it
// and goes out as its bus says.
void CSoundRender_Core::part_with(CSoundRender_Emitter* emitter)
{
    xr_unique_ptr<CSoundRender_Emitter> over(emitter);
    if (!over->has_voice())
        return;
    const bool ended = over->ended();
    m_parting.push_back({ .id = over->voice.id,
        .ended = ended,
        .lag = over->lag(m_air),
        .fade = mix().buses()[over->bus()].fade_out });
    take_voice(*over);
    if (!ended && mix().buses()[over->bus()].crossfade > 0.f)
        m_stopped.push_back({ std::move(over), m_parting.size() - 1 });
}

// Seconds a sound comes in over: when it takes over from one of the same owner that has just been stopped, that one goes
// out over them.
float CSoundRender_Core::take_over(const CSoundRender_Emitter& emitter)
{
    if (emitter.was_heard())
        return 0.f;
    const auto last = std::ranges::find_if(
        m_stopped, [&emitter](const Stopped& stopped) { return emitter.goes_on_from(*stopped.emitter); });
    if (last == m_stopped.end())
        return 0.f;
    const float seconds = mix().buses()[emitter.bus()].crossfade;
    m_parting[last->parting].fade = seconds;
    m_stopped.erase(last);
    return seconds;
}

void CSoundRender_Core::publish()
{
    if (!bPresent)
        return;
    SoundFrame& frame = m_mixer.next();
    frame.position = m_listener.position;
    frame.ahead = m_listener.ahead;
    frame.up = m_listener.up;
    frame.volume = m_world_volume;
    frame.volumes = mix().volumes();
    frame.range = SoundRanges(std::min(psSoundRange, u32(SoundRanges::Night)));
    frame.music_held = m_pauses > m_music_pauses;
    frame.effects = psSoundFlags.test(ss_EFX);
    for (u32 slot = 0; slot < SoundRooms::HEARD; ++slot)
        frame.rooms[slot] = m_rooms.heard(slot);
    frame.cache_budget = u64(psSoundCacheSizeMB) << 20;
    frame.voices.resize(m_voices.size());
    for (size_t place = 0; place < m_voices.size(); ++place)
    {
        if (m_voices[place])
            frame.voices[place] = m_voices[place]->voice;
        else
            frame.voices[place].id = 0;
    }
    frame.parting.clear();
    frame.parting.swap(m_parting);
    m_stopped.clear();
    m_mixer.publish();
}

// The device and the headphones the player has chosen in the options.
void CSoundRender_Core::follow_choice()
{
    if (xr_vector<xr_string> names; m_mixer.take_device_names(names))
        Parent.UpdateDevices(names);
    if (m_device_choice == snd_device_id && m_headphones == psSoundHeadphones)
        return;
    m_device_choice = snd_device_id;
    m_headphones = psSoundHeadphones;
    m_mixer.choose_device(Parent.DeviceName(m_device_choice), SoundDevice::Headphones(m_headphones));
}

void CSoundRender_Core::set_air(float temperature, float humidity)
{
    ScopeLock lock(&m_update_lock);
    if (!m_air.is(temperature, humidity))
        m_air.set(temperature, humidity);
}

void CSoundRender_Core::level_changed()
{
    m_rooms.reset();
    m_routes.reset();
    m_sky.reset();
    m_zone_stale = true;
}

void CSoundRender_Core::update_rooms(float dt)
{
    m_counts._rays = m_routes.rays() + m_sky.rays();
    if (!psSoundFlags.test(ss_EFX))
        return;
    auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene);
    if (!scene)
        return;

    // The authored zone or, outside one, the room the geometry forms. A zone with the room off (identity, open_space)
    // authors no room either.
    if (m_zone_stale && m_now >= m_next_zone)
    {
        m_zone_stale = false;
        m_next_zone = m_now + ZONE_PERIOD;
        const auto* env = scene->authored_environment(m_listener.position);
        if (env && (env->Room > -9999.f || !psSoundGeomReverb))
        {
            const SoundRoom room = SoundRoom::authored(*env);
            m_rooms.set_authored(&room);
            if (psSoundGeomReverb > 1)
                Msg("* [snd_env] authored '%s'", env->name.c_str());
        }
        else
            m_rooms.set_authored(nullptr);
    }
    m_rooms.set_listener(m_listener.position);
    m_rooms.update(scene->geometry(), m_air, dt, psSoundGeomReverb != 0, psSoundGeomReverb > 1);
    m_counts._rays += m_rooms.rays();
}

void CSoundRender_Core::play_music(const void* owner, const SoundMusicList& list)
{
    if (!bPresent)
        return;
    ScopeLock lock(&m_update_lock);
    m_music_owner = owner;
    m_music = list;
    m_music_pauses = m_pauses;
    give_music();
}

void CSoundRender_Core::stop_music(const void* owner)
{
    if (!bPresent)
        return;
    ScopeLock lock(&m_update_lock);
    if (m_music_owner != owner)
        return;
    m_music_owner = nullptr;
    m_mixer.stop_music();
}

void CSoundRender_Core::keep_music(const void* owner)
{
    if (!bPresent)
        return;
    ScopeLock lock(&m_update_lock);
    m_music_owner = owner;
    m_music_pauses = m_pauses;
    m_mixer.resume_music();
}

// With the streamer mode on, a copyrighted track gives way to its replacement or is passed over; nothing left is
// silence.
void CSoundRender_Core::give_music()
{
    if (!m_music_owner)
        return;
    SoundMusicQueue queue;
    queue.order_key = m_music.order_key;
    queue.next_track = m_music.next_track;
    queue.in_order = m_music.in_order;
    for (const SoundMusicTrack& asked : m_music.tracks)
    {
        SoundMusicQueue::Track track{ .volume = asked.volume };
        if (exists(asked.name.c_str()))
            track.sounds[0] = streamer_choice(i_create_source(asked.name.c_str()));
        else if (exists((asked.name + "_l").c_str()) && exists((asked.name + "_r").c_str()))
            track.sounds = { streamer_choice(i_create_source((asked.name + "_l").c_str())),
                streamer_choice(i_create_source((asked.name + "_r").c_str())) };
        else
            Msg("! SOUND: there is no music '%s'", asked.name.c_str());
        if (!track.sounds[0])
            continue;
        queue.tracks.push_back(track);
        queue.order.push_back({ asked.name, asked.weight });
    }
    if (queue.tracks.empty())
        m_mixer.stop_music();
    else
        m_mixer.play_music(std::move(queue));
}

void CSoundRender_Core::statistic(CSound_stats* dest, CSound_stats_ext* ext)
{
    ScopeLock lock(&m_update_lock);
    if (dest)
    {
        const SoundMixer::Counters mixer = m_mixer.report().counters;
        *dest = m_counts;
        dest->_streams = mixer.streams;
        dest->_dry = mixer.dry;
        dest->_cut = mixer.cut;
        dest->_mixer = mixer.longest;
    }
    if (!ext)
        return;
    for (CSoundRender_Scene* scene : m_scenes)
        for (const CSoundRender_Emitter* emitter : scene->get_emitters())
        {
            CSound_stats_ext::SItem item{};
            item._3D = !emitter->b2D;
            item._rendered = emitter->has_voice();
            item.params = emitter->p_source;
            item.volume = emitter->heard_volume();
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
    ScopeLock lock(&m_update_lock);
    const SoundMixer::Counters mixer = m_mixer.report().counters;
    m_update_timer.FrameEnd();
    font.OutNext("*** SOUND:    %2.2fms", m_update_timer.result);
    font.OutNext("Playing:      %d", m_counts._simulated);
    font.OutNext("Voices:       %d, %d fade out", mixer.voices, mixer.leaving);
    font.OutNext("Streams:      %d, dry %d", mixer.streams, mixer.dry);
    font.OutNext("Cut:          %d", mixer.cut);
    font.OutNext("Ways, rays:   %d, %d", m_counts._looks, m_counts._rays);
    font.OutNext("Events:       %d", m_counts._events);
    font.OutNext("Decoded:      %d, %d MB", mixer.cache.sounds, int(mixer.cache.bytes >> 20));
    font.OutNext("    HIT/MISS: %d/%d", mixer.cache.hits, mixer.cache.misses);
    font.OutNext("MIXER:        %2.2fms, up to %2.2fms", mixer.busy, mixer.longest);
    font.OutNext("HELD BACK:    %2.1f dB", mixer.mix.held_back);
    for (size_t i = 0; i < mix().buses().size(); ++i)
        if (const SoundMix::Meters::Bus& bus = mixer.mix.buses[i]; bus.loudness > BUS_SILENT)
            font.OutNext("%12s: %3.1f LUFS, %2.1f dB", mix().buses()[i].name.c_str(), bus.loudness, bus.ducked);
    m_update_timer.FrameStart();
}
