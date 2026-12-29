#pragma once

#include "SoundRender.h"
#include "SoundCatalog.h"
#include "SoundMixer.h"
#include "SoundPace.h"
#include "SoundPath.h"
#include "SoundRoom.h"
#include "SoundRoutes.h"
#include "SoundSelection.h"
#include "SoundSky.h"

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_smart_pointers.h"

#include <condition_variable>
#include <mutex>

// The game's side of the sound engine: the sounds by name, everything that plays, what of it the listener hears and in
// which room. Once a frame it leaves the mixer (SoundMixer.h) what is to sound and never waits for it.
class CSoundRender_Core final : public ISoundManager
{
    struct Listener
    {
        Fvector position{};
        Fvector ahead{ 0.f, 0.f, 1.f };
        Fvector up{ 0.f, 1.f, 0.f };
    };

public:
    CSoundManager& Parent;
    bool bPresent{};

private:
    SoundMixer m_mixer;
    SoundCatalog m_catalog;
    SoundOwners m_owners;
    u32 m_device_choice{};
    u32 m_headphones{};

    // Of everything that plays: sounds start from tasks that run side by side, and the main thread may pause them while
    // the update runs beside it. The update has it for as long as it goes through the sounds, never while it casts rays
    // and never while the world is told.
    Lock m_update_lock;
    // Of the scenes and of what stands in them: whoever changes that waits for an update to end. Taken before the other.
    Lock m_world_lock;
    xr_vector<CSoundRender_Scene*> m_scenes;
    // One whose place is empty is being read by somebody: the next who asks for it waits for him.
    std::mutex m_sources_lock;
    std::condition_variable m_source_read;
    xr_flat_hash_map<xr_string, xr_unique_ptr<CSoundRender_Source>, xr_string_hash, std::equal_to<>> m_sources;
    std::atomic<u32> m_starts{};

    // The voices by their places: whose each is.
    std::array<CSoundRender_Emitter*, SoundMixer::VOICES> m_voices{};
    xr_vector<u32> m_free_places;
    xr_vector<SoundFrame::Parting> m_parting; // since the last frame was given out
    // What was stopped in this update: the row of its voice in the list above.
    struct Stopped
    {
        xr_unique_ptr<CSoundRender_Emitter> emitter;
        size_t parting{};
    };
    xr_vector<Stopped> m_stopped;
    xr_vector<SoundSelection::Claim> m_claims;
    struct Look
    {
        float lateness{}, volume{};
        CSoundRender_Emitter* emitter{};
        SoundPath::Ends ends;
        u32 tries{};
    };
    xr_vector<Look> m_looks;
    // What the rays of an update go by, while the game may do with the sounds what it likes.
    struct Moment
    {
        Fvector listener{};
        SoundAir air;
        float dt{};
        bool ask_zone{};
        CSound_stats counts;
    };
    // The sounds of an update that the world hears.
    struct Told
    {
        sound_event* handler{};
        ref_sound sound;
        float range{};
    };
    xr_vector<Told> m_told;
    u32 m_last_voice{};

    SoundMixTable::Gains m_volumes{}; // of the buses, in this update

    double m_now{}; // by the mixer's clock, or the time the offline steps have made
    double m_events_at{}; // when the sound events were told of the time last

    Listener m_listener;
    std::atomic<float> m_world_volume{ 1.f };
    SoundAir m_air;
    SoundWind m_wind; // the same for a whole update
    SoundRooms m_rooms;
    std::array<SoundRoom, SoundRooms::HEARD> m_rooms_heard; // by the last update
    SoundRoutes m_routes;
    SoundSky m_sky;
    bool m_zone_stale{ true };
    double m_next_zone{};

    int m_pauses{};
    // Who the music plays for and what, and how many pauses there were when it was asked for: one that is older is not
    // its. Without an owner it is the one fading out.
    struct MusicClaim
    {
        const void* owner{};
        SoundMusicList list;
        int pauses{};
    };
    MusicClaim m_music;
    xr_vector<MusicClaim> m_music_beneath; // those it was taken over from and who still want theirs, the last one on top
    u32 m_music_asked{};                   // how many times

    // Who wants how much of which state.
    struct Wanted
    {
        u8 state{};
        xr_string owner;
        float share{};
    };
    mutable Lock m_states_lock;
    xr_vector<Wanted> m_states;
    [[nodiscard]] SoundMixTable::Shares wanted_states() const;

    SoundCost m_cost;
    CSound_stats m_counts;
    int m_streamer_mode{}; // the last update saw

    [[nodiscard]] bool opened(bool device);
    void update(double real_dt);
    void follow_choice();
    void follow_streamer_mode();
    [[nodiscard]] Moment advance(double real_dt);
    void cast_rays(Moment& now);
    [[nodiscard]] u32 look_for_ways();
    void listen_to_rooms(const CSoundRender_Scene& scene, const Moment& now);
    void hear(Moment& now);
    void part_with(CSoundRender_Emitter* emitter);
    [[nodiscard]] float take_over(const CSoundRender_Emitter& emitter);
    void select_voices();
    void publish();
    void claim_music(const void* owner);
    void give_music();

public:
    explicit CSoundRender_Core(CSoundManager& parent);
    ~CSoundRender_Core() override;

    // `catalog` is the file of the catalog; without one nothing is kept of what is read.
    void open(pcstr device, pcstr catalog);
    void open_offline(u32 rate, u32 speakers);
    // Offline: the next frame of the game, `seconds` after the last, and the next of the mix.
    void step(const Fvector& P, const Fvector& D, const Fvector& N, double seconds);
    void mix(float* samples, u32 frames) { m_mixer.render(samples, frames); }

    [[nodiscard]] SoundMixer::Counters counters() const { return m_mixer.report().counters; }

    void set_owners(const SoundOwners& owners) override { m_owners = owners; }
    [[nodiscard]] ObjectHandle owner(const IGameObject* object) const
    {
        return m_owners.handle ? m_owners.handle(object) : ObjectHandle{};
    }
    // Whether the object that makes the sound is there still.
    [[nodiscard]] bool owned(const CSound& sound) const { return sound.g_object && m_owners.there(sound.g_object); }

    ISoundScene* create_scene() override;
    void destroy_scene(ISoundScene*&) override;

    void _restart() override;

    pcstr prepare(pcstr name) override;
    [[nodiscard]] bool exists(pcstr name) const override;
    [[nodiscard]] xr_vector<xr_string> series(pcstr name, u32 count) const override;
    CSound* create(pcstr fName, esound_type sound_type, u32 game_type) override;
    [[nodiscard]] u8 bus(pcstr name) const override;
    [[nodiscard]] u8 rule(pcstr name) const override;
    [[nodiscard]] pcstr layers(const CSound& S) const override;
    void attach_tail(CSound& S, pcstr fName) override;
    void destroy(CSound& S) override;

    void stop_emitters() override;
    int pause_emitters(bool pauseState) override;
    void set_master_volume(float f) override { m_world_volume = f; }
    bool has_state(pcstr state) const override { return mix().find_state(state) != SoundMixTable::NONE; }
    void set_state(pcstr state, pcstr owner, float share) override;
    float state(pcstr state) const override;
    void drop_states() override;
    void set_air(float temperature, float humidity, const Fvector& wind) override;

    void play_music(const void* owner, const SoundMusicList& list) override;
    void stop_music(const void* owner) override;
    void keep_music(const void* owner) override;
    std::shared_ptr<SoundFeed> play_film(u32 rate, u32 channels, u32 speakers) override;

    void listen(const Fvector& P, const Fvector& D, const Fvector& N) override;
    void update() override;
    void statistic(CSound_stats* dest, CSound_stats_ext* ext) override;

    [[nodiscard]] Lock& update_lock() { return m_update_lock; }
    [[nodiscard]] Lock& world_lock() { return m_world_lock; }
    const Fvector& listener_position() override { return m_listener.position; }
    [[nodiscard]] const Fvector& listener_ahead() const { return m_listener.ahead; }
    [[nodiscard]] const Fvector& listener_up() const { return m_listener.up; }
    // Where a place on the player is.
    [[nodiscard]] Fvector on_listener(const SoundPlace& place) const;
    [[nodiscard]] const SoundMixTable& mix() const { return Parent.Mix(); }
    [[nodiscard]] const SoundRules& rules() const { return Parent.Rules(); }
    [[nodiscard]] float volume(u8 bus) const { return m_volumes[bus]; }
    [[nodiscard]] const SoundAir& air() const { return m_air; }
    [[nodiscard]] const SoundWind& wind() const { return m_wind; }
    [[nodiscard]] const SoundSky& sky() const { return m_sky; }
    // Of the scene the listener is in; none of any other.
    [[nodiscard]] const SoundRoutes* routes(const ISoundScene& scene) const
    {
        return &scene == DefaultSoundScene ? &m_routes : nullptr;
    }
    const SoundRoof& roof() const override { return m_sky.roof(); }
    void level_changed();
    // A sound of this update that the world hears within `range` metres.
    void tell_world(sound_event& handler, const ref_sound& sound, float range)
    {
        m_told.push_back({ &handler, sound, range });
    }

    // Of a sound that starts: the older ones have the lower numbers.
    [[nodiscard]] u32 number_start() { return m_starts.fetch_add(1, std::memory_order_relaxed); }
    // The voice is free for another sound; what it plays fades out.
    void take_voice(CSoundRender_Emitter& emitter);

    CSoundRender_Source* i_create_source(pcstr name);
    // The whole path of a sound by the game's name, or of the one that stands in for it; false when there is neither.
    [[nodiscard]] bool file_of(pcstr name, string_path& path) const;

    // The streamer mode (SoundRender_Rights.cpp): what plays for a source - itself while the mode lets it, the sound
    // named to play in its place, null when nothing does.
    CSoundRender_Source* streamer_choice(CSoundRender_Source* own);
    bool streamer_admits(ref_sound& S);
    void streamer_stop_copyrighted();
};

extern CSoundRender_Core* SoundRender;
