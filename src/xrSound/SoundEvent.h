// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Sound.h"
#include "xrCore/AnyButLast.h"

#include "xrCore/XMS/xms_assets.h"

// A sound that follows what its thing does: loops laid over one another by the thing's numbers - an engine's turns, its
// load, its speed - and sounds of its moments, a start or a change of gear. A module describes one in a .sndevent
// (docs/dead-air/MODDING.md, "A sound event"); what nobody has described is an event of one loop.
//
// It is one thread's at a time. What its numbers make of it reaches the recordings once a frame.
class SoundEvent
{
public:
    using Form = XMS::Assets::SoundEvent;

    static constexpr u32 LAYERS = 8; // at once
    static constexpr u32 NONE = u32(-1);

    SoundEvent() = default;
    SoundEvent(const SoundEvent&) = delete;
    SoundEvent& operator=(const SoundEvent&) = delete;
    ~SoundEvent();

    // The one a module describes under this name, else the recording of the name as a loop.
    [[nodiscard]] static Form form(pcstr name);

    void create(const Form& form, u32 game_type = sg_SourceType);
    void create(pcstr name, u32 game_type = sg_SourceType) { create(form(name), game_type); }
    void destroy();
    [[nodiscard]] explicit operator bool() const { return !m_layers.empty() || !m_moments.empty(); }

    // NONE when nothing of it follows that number, or has a sound for that moment: both are taken below in silence.
    [[nodiscard]] u32 number(pcstr name) const;
    [[nodiscard]] u32 moment(pcstr name) const;

    void set(u32 number, float value);
    // Of all of it, over what its numbers make.
    void set_volume(float volume);
    // The radius of what it comes from, in metres; from the next start on.
    void set_size(float radius) { m_size = radius; }

    // Its loops begin, at the numbers they have been told.
    void start(IGameObject* whose, const Fvector& at);
    void stop(bool deferred = false);
    [[nodiscard]] bool playing() const;

    // One of the moment's sounds; answers how many seconds it lasts.
    float play(u32 moment, IGameObject* whose, const Fvector& at);
    [[nodiscard]] bool playing(u32 moment) const;

    // Each of its recordings, whether it plays or not.
    template <class Take>
    void each(Take&& take) const
    {
        for (const Layer& layer : m_layers)
            take(layer.sound);
        for (const Moment& one : m_moments)
            for (const ref_sound& sound : one.sounds)
                take(sound);
    }

    // The sound engine's: every one that plays moves on by so many seconds.
    static void step(float seconds);

private:
    struct Number
    {
        xr_string name;
        float settles{};
        float aim{}, now{};
    };
    struct Curve
    {
        u32 by;
        xr_vector<Fvector2> points;
    };
    struct Fade
    {
        u32 by;
        Fvector2 in, out;
    };
    struct Shape
    {
        xr_vector<Fade> fades;
        xr_vector<Curve> gains, pitches;
        float gain{ 1.f }, pitch{ 1.f };
    };
    struct Layer
    {
        ref_sound sound;
        Shape shape;
        bool random_start{};
    };
    struct Moment
    {
        u32 when;
        xr_vector<ref_sound> sounds;
        AnyButLast takes;
        Shape shape;
        float vary_pitch{}, vary_level{};
    };
    using Reading = float Number::*;

    xr_vector<Number> m_numbers;
    xr_vector<xr_string> m_moment_names;
    xr_vector<Layer> m_layers;
    xr_vector<Moment> m_moments;
    float m_ai_distance{ -1.f };
    // The creatures hear one thing, whatever the player hears it made of: this layer, from so far.
    const Layer* m_heard{};
    float m_heard_from{};
    float m_min_distance{ -1.f }, m_max_distance{ -1.f };
    float m_volume{ 1.f };
    float m_size{ -1.f };
    bool m_running{};

    [[nodiscard]] u32 number_of(const xr_string& name, const Form& form);
    [[nodiscard]] Shape shape_of(const Form::Shape& shape, const Form& form);
    [[nodiscard]] float gain(const Shape& shape, Reading reading) const;
    [[nodiscard]] float pitch(const Shape& shape, Reading reading) const;
    void settle_in(const ref_sound& sound) const;
    void run(bool running);
    void move_on(float seconds);
};
