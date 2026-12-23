#pragma once

#include "SoundRender.h"
#include "SoundCache.h"
#include "SoundCatalog.h"
#include "SoundDevice.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Environment.h"

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_smart_pointers.h"
#include "xrCore/FTimer.h"

class CSoundRender_Core final : public ISoundManager
{
    struct SoundStatistics
    {
        CStatTimer Update;
        CStatTimer Render;

        SoundStatistics() { FrameStart(); }
        void FrameStart() { Update.FrameStart(); Render.FrameStart(); }
        void FrameEnd() { Update.FrameEnd(); Render.FrameEnd(); }
    };

    struct Listener
    {
        Fvector position{};
        Fvector ahead{ 0.f, 0.f, 1.f };
        Fvector up{ 0.f, 1.f, 0.f };
    };

public:
    CSoundManager& Parent;
    bool bPresent{};
    // Of the voices and the decoded sounds they play: the sound players of the NPCs start and stop sounds from tasks of
    // their own.
    Lock voices_lock;

private:
    SoundDevice m_device;
    SoundEffects m_effects;
    SoundCatalog m_catalog;
    SoundCache m_cache;
    u32 m_device_choice{};
    u32 m_headphones{};

    xr_vector<CSoundRender_Scene*> m_scenes;
    Lock m_sources_lock;
    xr_flat_hash_map<xr_string, xr_unique_ptr<CSoundRender_Source>, xr_string_hash, std::equal_to<>> m_sources;
    xr_vector<xr_unique_ptr<CSoundRender_Target>> m_targets;
    xr_vector<CSoundRender_Emitter*> m_waiting; // for a voice, in one update

    // In seconds of the player's time.
    CTimer m_timer;
    double m_now{};

    Listener m_listener;
    CSoundRender_Environment m_room, m_room_aim;
    bool m_room_stale{ true };
    double m_next_room{};

    SoundStatistics m_statistics;
    bool m_locked{};
    int m_streamer_mode{}; // the last update saw

    void create_voices(u32 count);
    void give_voices();
    void follow_choice();
    void update_room(float dt);

public:
    explicit CSoundRender_Core(CSoundManager& parent);
    ~CSoundRender_Core() override;

    void open(pcstr device, pcstr catalog);
    void open_offline(u32 rate, ALCenum channels, SoundDevice::Headphones headphones);

    [[nodiscard]] SoundDevice& device() { return m_device; }
    [[nodiscard]] SoundCache::Counters samples() const { return m_cache.counters(); }

    ISoundScene* create_scene() override;
    void destroy_scene(ISoundScene*&) override;

    void _restart() override;
    bool i_locked() override { return m_locked; }

    CSound* create(pcstr fName, esound_type sound_type, u32 game_type) override;
    void attach_tail(CSound& S, pcstr fName) override;
    void destroy(CSound& S) override;

    void stop_emitters() override;
    int pause_emitters(bool pauseState) override;
    void set_master_volume(float f) override;

    void update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R) override;
    // The same, `real_dt` seconds of the player's time after the last.
    void update(const Fvector& P, const Fvector& D, const Fvector& N, double real_dt);
    void render() override;
    void statistic(CSound_stats* dest, CSound_stats_ext* ext) override;
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;

    const Fvector& listener_position() override { return m_listener.position; }
    void refresh_sources() override;
    void env_apply() { m_room_stale = true; }

    CSoundRender_Source* i_create_source(pcstr name);

    // The streamer mode (SoundRender_Rights.cpp): what plays for a source - itself while the mode lets it, the sound
    // named to play in its place, null when nothing does.
    CSoundRender_Source* streamer_choice(CSoundRender_Source* own);
    bool streamer_admits(ref_sound& S, bool& flat);
    void streamer_stop_copyrighted();
};

extern CSoundRender_Core* SoundRender;
