#pragma once

#include "SoundRender_Environment.h"

#include <mutex>

class CSoundRender_Emitter;
struct SoundOccluder;

class CSoundRender_Scene final : public ISoundScene
{
public:
    ~CSoundRender_Scene() override;

    void stop_emitters() const override;
    int pause_emitters(bool pauseState) override;

    void set_handler(sound_event* E) override;

    void set_geometry_env(IReader* I) override;
    void set_geometry_som(IReader* I) override;
    void set_geometry_occ(CDB::MODEL* M, const Fbox& aabb) override;

    void set_user_env(CSound_environment* E) override;
    CSound_environment* get_environment(const Fvector& P) override;
    // The user's environment or the zone authored at P, nullptr outside them.
    CSoundRender_Environment* authored_environment(const Fvector& P);
    // The room the static geometry forms around P - its cover, size and openings - as an environment.
    bool probe_environment(const Fvector& P, CSoundRender_Environment& env, bool log);

    void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) override;
    void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) override;
    void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr, float gain = 1.f) override;

    float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion = 0.2f) override;
    // The share of the sound at P that walls let through to the listener.
    float get_occlusion(const Fvector& P, float R, SoundOccluder& occluder);

    void object_relcase(IGameObject* obj) override;

public:
    void update();

    auto  get_events_handler() const { return sound_event_handler; }
    auto& get_events() { return s_events; }
    auto& get_prev_events_count() { return s_events_prev_count; }

    auto& get_emitters() { return s_emitters; }

private:
    void play_at(ref_sound& S, IGameObject* O, const Fvector* pos, u32 flags, float delay);
    CSoundRender_Emitter* i_play(ref_sound& S, u32 flags, float delay);

    xr_vector<CSoundRender_Emitter*> s_emitters;
    // The NPC sound players run as parallel frame tasks and start emitters at the same time.
    // Everything else touching s_emitters runs on the main thread outside those tasks.
    std::mutex s_emitters_lock;

    using event = std::pair<ref_sound, float>;
    xr_vector<event> s_events;
    // While they are told: who hears one may start and stop sounds.
    xr_vector<event> s_events_told;
    size_t s_events_prev_count{};

    sound_event* sound_event_handler{};

    // Collider
    CDB::COLLIDER geom_DB;
    CDB::COLLIDER geom_probe;
    CDB::MODEL* geom_SOM{};
    CDB::MODEL* geom_MODEL{};
    CDB::MODEL* geom_ENV{};

    bool bUserEnvironment{};
    CSoundRender_Environment s_user_environment;

    int m_iPauseCounter{ 1 };
};
