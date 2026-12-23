#pragma once

#include "SoundStream.h"

class CSoundRender_Emitter;
class SoundCache;
class SoundEffects;

// A voice: one source of OpenAL that plays an emitter, from the decoded sample of a short sound or from a stream.
class CSoundRender_Target final : Noncopyable
{
    SoundCache& m_cache;
    SoundEffects& m_effects;

    ALuint m_source{};
    SoundStream m_stream;
    CSoundRender_Source* m_sampled{}; // whose sample plays, null for a stream
    CSoundRender_Emitter* m_emitter{};
    float m_priority{ -1.f };
    bool m_sounding{};
    bool m_finishing{}; // the emitter is done, the last of it is still to be heard

    // What the source was told last.
    struct Parameters
    {
        Fvector position{};
        float min_distance{}, max_distance{}, rolloff{};
        float gain{}, pitch{}, pan{};
        int occlusion{};
        bool relative{}, direct{}, room{};
    } m_told;
    bool m_room{};
    bool m_pans{}; // the mixer takes one channel as two, balanced between them

    void set_parameters(bool all);
    void begin();
    void let_go();

public:
    CSoundRender_Target(SoundCache& cache, SoundEffects& effects) : m_cache(cache), m_effects(effects) {}

    bool create();
    void destroy();

    [[nodiscard]] CSoundRender_Emitter* get_emitter() const { return m_emitter; }
    // The sound itself runs; until then its emitter stands still at the place it is to start from.
    [[nodiscard]] bool sounding() const { return m_sounding; }
    [[nodiscard]] bool available() const { return !m_emitter && !m_finishing && !m_stream.busy(); }
    // Can be taken from the emitter it plays at once.
    [[nodiscard]] bool yields() const { return m_emitter && !m_stream.busy(); }

    [[nodiscard]] float get_priority() const { return m_priority; }
    void set_priority(float priority) { m_priority = priority; }

    void start(CSoundRender_Emitter* emitter);
    // From the emitter's present place, which is not the one that is heard.
    void restart();
    void stop();
    // The emitter has come to its end: what the device has not played of it yet is still heard.
    void finish();
    // Once a frame.
    void render();
    // Until no task works for it any more.
    void settle() { m_stream.settle(); }
};
