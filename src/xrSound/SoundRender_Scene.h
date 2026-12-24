#pragma once

#include "SoundGeometry.h"
#include "SoundRender_Environment.h"

class CSoundRender_Emitter;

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
    void set_obstacles(std::span<const SoundObstacle> obstacles) override;
    float open_sky(const Fvector& at) const override { return m_geometry.sky_over(at); }

    void set_user_env(CSound_environment* E) override;
    CSound_environment* get_environment(const Fvector& P) override;
    // The user's environment or the zone authored at P, nullptr outside them.
    CSoundRender_Environment* authored_environment(const Fvector& P);
    [[nodiscard]] const SoundGeometry& geometry() const { return m_geometry; }

    void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) override;
    void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) override;
    void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr, float gain = 1.f,
        const SoundPart& part = {}) override;

    float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion = 0.2f) override;

    void object_relcase(IGameObject* obj) override;

public:
    // Tells the world of the sounds it hears and returns how many they were.
    size_t update();

    auto  get_events_handler() const { return sound_event_handler; }
    auto& get_events() { return s_events; }

    auto& get_emitters() { return s_emitters; }

private:
    void play_at(ref_sound& S, IGameObject* O, const Fvector* pos, u32 flags, float delay);
    CSoundRender_Emitter* i_play(ref_sound& S, const CSound_source& named, u32 flags, float delay);

    xr_vector<CSoundRender_Emitter*> s_emitters;
    // Of the update that is under way.
    xr_vector<std::pair<ref_sound, float>> s_events;

    sound_event* sound_event_handler{};

    // Collider
    CDB::COLLIDER geom_DB;
    CDB::MODEL* geom_ENV{};
    SoundGeometry m_geometry;

    bool bUserEnvironment{};
    CSoundRender_Environment s_user_environment;

    int m_iPauseCounter{ 1 };
};
