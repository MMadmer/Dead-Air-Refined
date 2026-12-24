#pragma once

#include "SoundRender.h"
#include "SoundStream.h"

// The triangle that muffled a sound last: the first to be asked the next time.
struct SoundOccluder
{
    Fvector verts[3]{};
    u32 ground{}; // CDB::MODEL::terrain_serial() the triangle is of
};

// One playing of a sound: how far it is in the sound, how loud the listener would hear it and when the world does,
// whether a voice (CSoundRender_Target) sounds it at the moment or not.
class CSoundRender_Emitter final : public CSound_emitter
{
public:
    enum State : u8
    {
        stStopped,
        stDelayed,
        stStarting,
        stPlaying,
    };

    CSoundRender_Scene* scene{};
    CSoundRender_Target* target{};
    ref_sound owner_data;

    CSound_params p_source{};
    float priority_scale{ 1.f };
    float smooth_volume{ 1.f };
    float occluder_volume{ 1.f };
    float fade_volume{ 1.f };
    bool b2D{};
    bool bIgnoringTimeFactor{};

private:
    State m_state{ stStopped };
    bool m_looped{};
    bool m_stopping{};
    bool m_audible{};
    int m_paused{};
    float m_delay{};
    float m_to_event{};
    double m_place{};      // in the sound, in seconds of the sound itself
    double m_length{};
    double m_played{};     // seconds since the start, whatever the speed
    double m_seek{ -1. };  // where it is to go on from, none below zero
    SoundChain m_chain;
    SoundOccluder m_occluder;

    [[nodiscard]] float slider() const;
    [[nodiscard]] float attenuation() const;
    [[nodiscard]] float occlusion();
    [[nodiscard]] double speed() const { return std::clamp(p_source.freq, EPS_L, 100.f); }
    [[nodiscard]] bool advance(float dt);
    [[nodiscard]] bool listen(float dt);
    void propagate();
    void release_voice();
    void release_owner();

public:
    explicit CSoundRender_Emitter(CSoundRender_Scene* scene) : scene(scene) {}
    ~CSoundRender_Emitter() override { forget_events(); }

    [[nodiscard]] CSoundRender_Source* source() const { return (CSoundRender_Source*)owner_data->handle; }
    [[nodiscard]] const SoundChain& chain() const { return m_chain; }
    [[nodiscard]] double place() const { return m_place; }
    [[nodiscard]] bool looped() const { return m_looped; }
    [[nodiscard]] bool isPlaying() const { return m_state != stStopped; }
    // The room is heard on what sounds in the world, a weapon in the player's hands among it; music and the interface
    // are in no room.
    [[nodiscard]] bool in_room() const { return !b2D || (owner_data->g_object && owner_data->s_type != st_Music); }
    [[nodiscard]] float priority() const;
    // Loud enough for a voice, and without one.
    [[nodiscard]] bool wants_voice() const { return m_audible && !target; }

    void start(const ref_sound& owner, u32 flags, float delay);
    // `dt` in seconds of the sound's own time, which the time factor slows, `real_dt` in the player's.
    void update(float dt, float real_dt);
    void attach(CSoundRender_Source* tail);
    void rewind();
    void pause(bool paused, int id);
    // The voice goes to a more important sound.
    void cancel() { release_voice(); }
    // The voice ran dry and goes on from there.
    void resumed_at(double place) { m_place = place; }
    void forget_events();

    bool is_2D() override { return b2D; }
    void switch_to_2D() override;
    void switch_to_3D() override { b2D = false; }
    void set_position(const Fvector& pos) override;
    void set_frequency(float scale) override;
    void set_range(float min, float max) override;
    void set_volume(float vol) override;
    void set_priority(float p) override { priority_scale = p; }
    void set_time(float t) override;
    void stop(bool isDeffered) override;
    void set_ignore_time_factor(bool ignore) override { bIgnoringTimeFactor = ignore; }
    const CSound_params* get_params() override { return &p_source; }
    u32 play_time() override;
};
