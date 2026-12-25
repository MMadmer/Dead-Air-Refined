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
    void set_obstacles(std::span<const SoundObstacle> obstacles, const Fvector& around, float reach) override;
    float open_sky(const Fvector& at) const override { return m_geometry.sky_over(at); }

    // The zone the level's author has drawn round P, nullptr outside them.
    [[nodiscard]] const CSoundRender_Environment* authored_environment(const Fvector& P) const;
    [[nodiscard]] const SoundGeometry& geometry() const { return m_geometry; }

    void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) override;
    void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) override;
    void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr, float gain = 1.f,
        const SoundPart& part = {}) override;

    float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion = 0.2f) override;

public:
    [[nodiscard]] sound_event* handler() const { return sound_event_handler; }
    auto& get_emitters() { return s_emitters; }

private:
    void play_at(ref_sound& S, IGameObject* O, const Fvector* pos, u32 flags, float delay);
    CSoundRender_Emitter* i_play(ref_sound& S, const CSound_source& named, u32 flags, float delay);

    xr_vector<CSoundRender_Emitter*> s_emitters;

    sound_event* sound_event_handler{};

    sound_mesh::Owned geom_ENV;
    SoundGeometry m_geometry;

    int m_iPauseCounter{ 1 };
};
