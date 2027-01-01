#include "stdafx.h"

#include "SoundEvent.h"
#include "SoundNames.h"
#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrCore/Tuning.h"

#include <chrono>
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
HeldVolume psSoundHeldEffects, psSoundHeldMusic;
float psSoundVShock = 1.f;
int psSoundCacheSizeMB = 96;
u32 psSoundHeadphones = 0;
u32 psSoundMono = 0;

static u32 chosen_headphones() { return psSoundMono ? u32(SoundDevice::Headphones::Mono) : psSoundHeadphones; }

CSoundRender_Core* SoundRender = nullptr;

namespace
{
// configs\engine\sound_ways.ltx: the looks for the ways of sounds in one update.
struct SoundLooksData
{
    u32 most, kept, thorough;
    double zone_period;

    void Read(const Tuning::Section& in)
    {
        in(most, "most");
        in(kept, "kept", 0, most);
        in(thorough, "thorough");
        read_seconds(in, zone_period, "zone_period");
    }
};
const Tuning::Table<SoundLooksData> g_sound_looks{"engine_sound_looks"};

constexpr size_t LOOKS_OF_A_TASK = 4;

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
    {
        string_path sounds;
        m_catalog.open(catalog, FS.update_path(sounds, "$game_sounds$", ""));
    }
    m_device_choice = snd_device_id;
    m_headphones = chosen_headphones();
    bPresent = opened(m_mixer.open(Parent.Outputs(), device, SoundDevice::Headphones(m_headphones)));
}

void CSoundRender_Core::open_offline(u32 rate, u32 speakers) { bPresent = opened(m_mixer.open_offline(rate, speakers)); }

bool CSoundRender_Core::opened(bool device)
{
    m_free_places.resize(m_voices.size());
    std::iota(m_free_places.rbegin(), m_free_places.rend(), 0u);
    m_now = m_mixer.now();
    m_air.rest();
    return device;
}

ISoundScene* CSoundRender_Core::create_scene()
{
    ScopeLock lock(&m_update_lock);
    return m_scenes.emplace_back(xr_new<CSoundRender_Scene>());
}

void CSoundRender_Core::destroy_scene(ISoundScene*& sound_scene)
{
    ScopeLock world(&m_world_lock);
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

void CSoundRender_Core::follow_pauses()
{
    ScopeLock lock(&m_update_lock);
    for (CSoundRender_Scene* scene : m_scenes)
        for (CSoundRender_Emitter* emitter : scene->get_emitters())
            if (emitter->has_voice() && emitter->isPlaying())
                emitter->tell_held();
    publish();
}

void CSoundRender_Core::_restart()
{
    ScopeLock lock(&m_update_lock);
    m_device_choice = u32(-1);
    m_zone_stale = true;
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

// The files of a series are listed at once, by the beginning of their names. Name by name is asked only for what the
// table of the rules may have another sound for, and where a dot in the name makes an extension of the number.
xr_vector<xr_string> CSoundRender_Core::series(pcstr name, u32 count) const
{
    xr_vector<xr_string> found;
    if (exists(name))
        found.emplace_back(name);

    const auto numbered = [name](u32 number) {
        string16 digits;
        return xr_string(name) + xr_itoa(int(number), digits, 10);
    };
    xr_string beginning = id_of(numbered(0).c_str());
    beginning.pop_back();
    if (strext(name) || rules().replaces(beginning))
    {
        for (u32 number = 0; number < count; ++number)
            if (xr_string one = numbered(number); exists(one.c_str()))
                found.push_back(std::move(one));
        return found;
    }

    xr_vector<u32> numbers;
    for (const pcstr folder : { "$level$", "$game_sounds$" })
    {
        string_path path;
        FS.update_path(path, folder, beginning.c_str());
        const size_t length = xr_strlen(path);
        for (const pcstr file : FS.names_beginning_with(path))
            if (const auto number = SoundNames::number_of(file + length); number && *number < count)
                numbers.push_back(*number);
    }
    std::ranges::sort(numbers);
    const auto again = std::ranges::unique(numbers);
    numbers.erase(again.begin(), again.end());
    std::ranges::transform(numbers, std::back_inserter(found), numbered);
    return found;
}

pcstr CSoundRender_Core::prepare(pcstr name)
{
    const CSoundRender_Source* source = bPresent ? i_create_source(name) : nullptr;
    return source ? source->path() : nullptr;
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
    const auto begun = std::chrono::steady_clock::now();
    m_catalog.update(m_now);
    follow_streamer_mode();
    {
        ScopeLock world(&m_world_lock);
        Moment now = advance(real_dt);
        cast_rays(now);
        hear(now);
    }
    // Who hears a sound may start and stop sounds: the next frame's.
    for (const Told& told : m_told)
        told.handler(told.sound, told.range);
    m_told.clear();

    ScopeLock lock(&m_update_lock);
    m_cost.add(std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(), m_now);
}

// What may no longer play when the mode has come on stops before the update.
void CSoundRender_Core::follow_streamer_mode()
{
    if (std::exchange(m_streamer_mode, psSoundStreamerMode) == psSoundStreamerMode)
        return;
    if (m_streamer_mode)
    {
        ScopeLock lock(&m_update_lock);
        streamer_stop_copyrighted();
    }
    give_music();
}

// Everything that plays moves on, and those that are to look for their ways are known.
CSoundRender_Core::Moment CSoundRender_Core::advance(double real_dt)
{
    ScopeLock lock(&m_update_lock);
    m_now += real_dt;
    m_wind.follow(float(real_dt));
    m_volumes = mix().volumes();
    const SoundMixer::Report report = m_mixer.report();
    Moment now{ .listener = m_listener.position, .air = m_air, .dt = float(real_dt) };
    now.counts._rendered = report.counters.voices;
    if (m_zone_stale && m_now >= m_next_zone)
    {
        m_zone_stale = false;
        m_next_zone = m_now + g_sound_looks->zone_period;
        now.ask_zone = true;
    }
    m_looks.clear();
    for (CSoundRender_Scene* scene : m_scenes)
        for (CSoundRender_Emitter* emitter : scene->get_emitters())
        {
            const SoundMixer::Stood stood =
                emitter->has_voice() ? report.stood[emitter->place] : SoundMixer::Stood{};
            emitter->update(now.dt, stood.id == emitter->voice.id ? stood.seconds : 0.f, now.air);
            if (const float late = emitter->lateness(); late >= 1.f)
                m_looks.push_back({ late, emitter->straight_volume(), emitter, emitter->ends() });
        }
    return now;
}

// The ways of the sounds, the rooms and the open air: all that goes by the level and nothing that the game may change
// meanwhile. (An emitter lives until this update has let it go.)
void CSoundRender_Core::cast_rays(Moment& now)
{
    const auto* scene = static_cast<const CSoundRender_Scene*>(DefaultSoundScene);
    if (scene)
    {
        m_routes.update(scene->geometry(), now.listener, now.dt);
        m_sky.update(scene->geometry(), now.listener, now.dt);
        now.counts._rays = m_routes.rays() + m_sky.rays();
    }
    now.counts._looks = look_for_ways();
    if (scene && psSoundFlags.test(ss_EFX))
    {
        listen_to_rooms(*scene, now);
        now.counts._rays += m_rooms.rays();
    }
}

// Every sound that begins looks before it is heard, the others in turns. When more begin than can look at once, the
// loudest do, and of the others only the straight way is known until it is their turn.
u32 CSoundRender_Core::look_for_ways()
{
    const auto looked = std::partition(
        m_looks.begin(), m_looks.end(), [](const Look& look) { return look.lateness == flt_max; });
    const size_t fresh = size_t(looked - m_looks.begin()), known = m_looks.size() - fresh;
    const size_t most = g_sound_looks->most, kept = g_sound_looks->kept, thorough = g_sound_looks->thorough;
    const size_t first = std::min(fresh, most - std::min(known, kept));
    const size_t again = std::min(known, most - first);
    std::partial_sort(m_looks.begin(), m_looks.begin() + first, looked,
        [](const Look& a, const Look& b) { return a.volume > b.volume; });
    std::partial_sort(looked, looked + again, m_looks.end(),
        [](const Look& a, const Look& b) { return a.lateness > b.lateness; });
    for (size_t i = 0; i < fresh + again; ++i)
        m_looks[i].tries = i < std::min(first, thorough) ? SoundPath::first_tries() :
            i < first || i >= fresh                      ? SoundPath::usual_tries() :
                                                           0;
    const TaskRange<size_t> all(0, fresh + again, LOOKS_OF_A_TASK);
    xr_parallel_for("sound: ways", all, [this](const TaskRange<size_t>& part) {
        for (size_t i = part.begin(); i != part.end(); ++i)
            m_looks[i].emitter->look(m_looks[i].ends, m_looks[i].tries);
    });
    return u32(first + again);
}

void CSoundRender_Core::hear(Moment& now)
{
    ScopeLock lock(&m_update_lock);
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
        now.counts._simulated += u32(scene->get_emitters().size());
    }
    select_voices();
    for (u32 slot = 0; slot < SoundRooms::HEARD; ++slot)
        m_rooms_heard[slot] = m_rooms.heard(slot);
    now.counts._events = u32(m_told.size());
    m_counts = now.counts;
    publish();
}

void CSoundRender_Core::select_voices()
{
    const size_t heard = SoundSelection::choose(
        m_claims, std::min(size_t(psSoundTargets), m_voices.size()), mix().limits());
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
    frame.states = wanted_states();
    frame.range = SoundRanges(std::min(psSoundRange, u32(SoundRanges::Night)));
    frame.music_held = g_pauseMngr().Holds(m_music.begun);
    frame.effects = psSoundFlags.test(ss_EFX);
    for (u32 slot = 0; slot < SoundRooms::HEARD; ++slot)
        frame.rooms[slot] = m_rooms_heard[slot];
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
    Parent.UpdateDevices();
    if (m_device_choice == snd_device_id && m_headphones == chosen_headphones())
        return;
    m_device_choice = snd_device_id;
    m_headphones = chosen_headphones();
    m_mixer.choose_device(Parent.DeviceName(m_device_choice), SoundDevice::Headphones(m_headphones));
}

void CSoundRender_Core::set_state(pcstr state, pcstr owner, float share)
{
    const u8 index = mix().find_state(state);
    if (index == SoundMixTable::NONE)
        return;
    share = std::clamp(share, 0.f, 1.f);
    ScopeLock lock(&m_states_lock);
    const auto it = std::ranges::find_if(
        m_states, [&](const Wanted& wanted) { return wanted.state == index && wanted.owner == owner; });
    if (it == m_states.end())
    {
        if (share > 0.f)
            m_states.push_back({ index, owner, share });
    }
    else if (share > 0.f)
        it->share = share;
    else
        m_states.erase(it);
}

SoundMixTable::Shares CSoundRender_Core::wanted_states() const
{
    SoundMixTable::Shares shares{};
    ScopeLock lock(&m_states_lock);
    for (const Wanted& wanted : m_states)
        shares[wanted.state] = std::max(shares[wanted.state], wanted.share);
    return shares;
}

float CSoundRender_Core::state(pcstr state) const
{
    const u8 index = mix().find_state(state);
    return index != SoundMixTable::NONE ? wanted_states()[index] : 0.f;
}

void CSoundRender_Core::drop_states()
{
    ScopeLock lock(&m_states_lock);
    m_states.clear();
    psSoundVFactor = 1.f;
    psSoundHeldEffects.release();
    psSoundHeldMusic.release();
    psSoundVShock = 1.f;
}

void CSoundRender_Core::set_air(float temperature, float humidity, const Fvector& wind)
{
    ScopeLock lock(&m_update_lock);
    m_wind.tell(wind);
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

void CSoundRender_Core::listen_to_rooms(const CSoundRender_Scene& scene, const Moment& now)
{
    // The authored zone or, outside one, the room the geometry forms. A zone with the room off (identity, open_space)
    // authors no room either.
    if (now.ask_zone)
    {
        const auto* env = scene.authored_environment(now.listener);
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
    m_rooms.set_listener(now.listener);
    m_rooms.update(scene.geometry(), now.air, now.dt, psSoundGeomReverb != 0, psSoundGeomReverb > 1);
}

// The music is the owner's from now on; whoever had it waits beneath.
void CSoundRender_Core::claim_music(const void* owner)
{
    std::erase_if(m_music_beneath, [owner](const MusicClaim& claim) { return claim.owner == owner; });
    if (m_music.owner && m_music.owner != owner)
        m_music_beneath.push_back(m_music);
    m_music.owner = owner;
    m_music.begun = g_pauseMngr().SoundBegins();
}

void CSoundRender_Core::play_music(const void* owner, const SoundMusicList& list)
{
    if (!bPresent)
        return;
    {
        ScopeLock lock(&m_update_lock);
        claim_music(owner);
        m_music.list = list;
        ++m_music_asked;
    }
    give_music();
}

void CSoundRender_Core::stop_music(const void* owner)
{
    if (!bPresent)
        return;
    {
        ScopeLock lock(&m_update_lock);
        if (m_music.owner != owner)
        {
            std::erase_if(m_music_beneath, [owner](const MusicClaim& claim) { return claim.owner == owner; });
            return;
        }
        ++m_music_asked;
        if (m_music_beneath.empty())
        {
            m_music.owner = nullptr;
            m_mixer.stop_music();
            Msg("* [screens] music over");
            return;
        }
        m_music = std::move(m_music_beneath.back());
        m_music_beneath.pop_back();
    }
    give_music();
}

void CSoundRender_Core::keep_music(const void* owner)
{
    if (!bPresent)
        return;
    ScopeLock lock(&m_update_lock);
    claim_music(owner);
    m_mixer.resume_music();
}

std::shared_ptr<SoundFeed> CSoundRender_Core::play_film(u32 rate, u32 channels, u32 speakers)
{
    if (!bPresent)
        return nullptr;
    auto feed = std::make_shared<SoundFeed>(rate, channels, speakers);
    return m_mixer.play_film(feed) ? feed : nullptr;
}

// With the streamer mode on, a copyrighted track gives way to its replacement or is passed over; nothing left is
// silence. (The files are opened while nobody waits for the sounds.)
void CSoundRender_Core::give_music()
{
    SoundMusicList list;
    u32 asked;
    {
        ScopeLock lock(&m_update_lock);
        if (!m_music.owner)
            return;
        list = m_music.list;
        asked = m_music_asked;
    }
    SoundMusicQueue queue;
    queue.order_key = list.order_key;
    queue.next_track = list.next_track;
    queue.in_order = list.in_order;
    for (const SoundMusicTrack& track_asked : list.tracks)
    {
        const xr_string& name = track_asked.name;
        SoundMusicQueue::Track track{ .volume = track_asked.volume };
        if (exists(name.c_str()))
            track.sounds[0] = streamer_choice(i_create_source(name.c_str()));
        else if (exists((name + "_l").c_str()) && exists((name + "_r").c_str()))
            track.sounds = { streamer_choice(i_create_source((name + "_l").c_str())),
                streamer_choice(i_create_source((name + "_r").c_str())) };
        else
        {
            Msg("! SOUND: there is no music '%s'", name.c_str());
            continue;
        }
        if (!track.sounds[0])
        {
            Msg("* [screens] music: %s is copyrighted - passed over", name.c_str());
            continue;
        }
        queue.tracks.push_back(track);
        queue.order.push_back({ name, track_asked.weight });
    }

    ScopeLock lock(&m_update_lock);
    // Another list was asked for meanwhile, or none.
    if (asked != m_music_asked)
        return;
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
        dest->_update = m_cost.last;
        dest->_update_longest = m_cost.longest;
        dest->_leaving = mixer.leaving;
        dest->_streams = mixer.streams;
        dest->_dry = mixer.dry;
        dest->_cut = mixer.cut;
        dest->_mixer = mixer.cost.last;
        dest->_mixer_longest = mixer.cost.longest;
        dest->_decoded = mixer.cache.sounds;
        dest->_decoded_bytes = mixer.cache.bytes;
        dest->_hits = mixer.cache.hits;
        dest->_misses = mixer.cache.misses;
        dest->_held_back = mixer.mix.held_back;
        static_assert(SoundMixTable::BUSES == std::tuple_size_v<decltype(dest->_buses)>);
        for (size_t i = 0; i < mix().buses().size(); ++i)
            dest->_buses[i] = { mix().buses()[i].name.c_str(), mixer.mix.buses[i].loudness, mixer.mix.buses[i].ducked };
        static_assert(SoundMixTable::STATES == std::tuple_size_v<decltype(dest->_states)>);
        for (size_t i = 0; i < mix().states().size(); ++i)
            dest->_states[i] = { mix().states()[i].name.c_str(), mixer.mix.states[i] };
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
