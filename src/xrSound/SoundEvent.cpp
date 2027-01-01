// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundEvent.h"
#include "SoundAcoustics.h"

#include "xrCore/Threading/ScopeLock.hpp"
#include "xrCore/Tuning.h"

#include <span>

namespace
{
// configs\engine\sound_events.ltx
struct SoundEventLayersData
{
    u32 at_once;

    void Read(const Tuning::Section& in) { in(at_once, "at_once"); }
};
const Tuning::Table<SoundEventLayersData> g_sound_event_layers{"engine_sound_event_layers"};

Lock running_events_lock; // creatures and machines start sounds side by side
xr_vector<SoundEvent*> running_events;

// How much of the way from range.x to range.y is behind.
float way_gone(float x, const Fvector2& range)
{
    if (x >= range.y)
        return 1.f;
    return x <= range.x ? 0.f : (x - range.x) / (range.y - range.x);
}

float on_curve(const xr_vector<Fvector2>& points, float x)
{
    const auto next = std::ranges::upper_bound(points, x, {}, [](const Fvector2& point) { return point.x; });
    if (next == points.begin())
        return points.front().y;
    if (next == points.end())
        return points.back().y;
    const Fvector2& from = *(next - 1);
    return from.y + (next->y - from.y) * (x - from.x) / (next->x - from.x);
}
} // namespace

SoundEvent::~SoundEvent() { destroy(); }

SoundEvent::Form SoundEvent::form(pcstr name)
{
    if (const Form* described = XMS::Assets::FindSoundEvent(name))
        return *described;
    Form loop;
    if (name && *name)
        loop.layers.push_back({ .sound = name });
    return loop;
}

u32 SoundEvent::number_of(const xr_string& name, const Form& form)
{
    if (const u32 known = number(name.c_str()); known != NONE)
        return known;
    m_numbers.push_back({ .name = name, .settles = form.Settles(name) });
    return u32(m_numbers.size() - 1);
}

SoundEvent::Shape SoundEvent::shape_of(const Form::Shape& shape, const Form& form)
{
    Shape made{ .gain = shape.gain, .pitch = shape.pitch };
    for (const Form::Fade& fade : shape.fades)
        made.fades.push_back({ number_of(fade.by, form), fade.in, fade.out });
    for (const Form::Curve& curve : shape.gains)
        made.gains.push_back({ number_of(curve.by, form), curve.points });
    for (const Form::Curve& curve : shape.pitches)
        made.pitches.push_back({ number_of(curve.by, form), curve.points });
    return made;
}

void SoundEvent::create(const Form& form, u32 game_type)
{
    destroy();
    m_ai_distance = form.ai_distance;
    m_min_distance = form.min_distance;
    m_max_distance = form.max_distance;

    const auto recording = [&](const xr_string& name) {
        ref_sound sound;
        sound.create(name.c_str(), st_Effect, game_type);
        if (!form.bus.empty())
            sound.set_bus(form.bus.c_str());
        return sound;
    };
    const u32 most = g_sound_event_layers->at_once;
    if (form.layers.size() > most)
        Msg("! %s: %zu layers, the first %u are played", form.file.c_str(), form.layers.size(), most);
    for (const Form::Layer& layer : std::span(form.layers).first(std::min(form.layers.size(), size_t(most))))
        m_layers.push_back({ recording(layer.sound), shape_of(layer.shape, form), layer.random_start });
    for (const Form::Moment& one : form.moments)
    {
        u32 when = moment(one.when.c_str());
        if (when == NONE)
        {
            when = u32(m_moment_names.size());
            m_moment_names.push_back(one.when);
        }
        Moment& made = m_moments.emplace_back();
        made.when = when;
        made.shape = shape_of(one.shape, form);
        made.vary_pitch = one.vary_pitch;
        made.vary_level = one.vary_level;
        for (const xr_string& name : one.sounds)
            made.sounds.push_back(recording(name));
    }
}

void SoundEvent::destroy()
{
    stop();
    each([](const ref_sound& sound) { sound.stop(); });
    m_heard = nullptr;
    m_layers.clear();
    m_moments.clear();
    m_moment_names.clear();
    m_numbers.clear();
}

u32 SoundEvent::number(pcstr name) const
{
    const auto found = std::ranges::find_if(m_numbers, [name](const Number& one) { return one.name == name; });
    return found != m_numbers.end() ? u32(found - m_numbers.begin()) : NONE;
}

u32 SoundEvent::moment(pcstr name) const
{
    const auto found = std::ranges::find_if(m_moment_names, [name](const xr_string& one) { return one == name; });
    return found != m_moment_names.end() ? u32(found - m_moment_names.begin()) : NONE;
}

void SoundEvent::set(u32 number, float value)
{
    VERIFY(_valid(value));
    if (number < m_numbers.size() && _valid(value))
        m_numbers[number].aim = value;
}

void SoundEvent::set_volume(float volume) { m_volume = std::max(volume, 0.f); }

float SoundEvent::gain(const Shape& shape, Reading reading) const
{
    float gain = shape.gain;
    for (const Fade& fade : shape.fades)
    {
        const float x = m_numbers[fade.by].*reading;
        gain *= std::sin(PI_DIV_2 * way_gone(x, fade.in)) * std::max(std::cos(PI_DIV_2 * way_gone(x, fade.out)), 0.f);
    }
    for (const Curve& curve : shape.gains)
        gain *= on_curve(curve.points, m_numbers[curve.by].*reading);
    return gain;
}

float SoundEvent::pitch(const Shape& shape, Reading reading) const
{
    float pitch = shape.pitch;
    for (const Curve& curve : shape.pitches)
        pitch *= on_curve(curve.points, m_numbers[curve.by].*reading);
    return pitch;
}

// What every playing of it has from its beginning.
void SoundEvent::settle_in(const ref_sound& sound) const
{
    if (m_size >= 0.f)
        sound.set_size(m_size);
    if (m_min_distance < 0.f && m_max_distance < 0.f)
        return;
    const CSound_params& own = *sound.get_params();
    sound.set_range(m_min_distance >= 0.f ? m_min_distance : own.min_distance,
        m_max_distance >= 0.f ? m_max_distance : own.max_distance);
}

void SoundEvent::start(IGameObject* whose, const Fvector& at)
{
    for (Number& one : m_numbers)
        one.now = one.aim;

    m_heard = nullptr;
    m_heard_from = m_ai_distance;
    for (Layer& layer : m_layers)
    {
        layer.sound.play_at_pos(whose, at, sm_Looped);
        if (!layer.sound._feedback())
            continue;
        settle_in(layer.sound);
        if (layer.random_start)
            layer.sound.set_time(::Random.randF(layer.sound.get_length_sec()));
        if (m_ai_distance < 0.f)
            m_heard_from = std::max(m_heard_from, layer.sound.get_params()->max_ai_distance);
        if (!m_heard)
            m_heard = &layer;
        layer.sound._feedback()->set_ai_hearing(0.f, 0.f);
    }
    move_on(0.f);
    run(true);
}

void SoundEvent::stop(bool deferred)
{
    run(false);
    for (const Layer& layer : m_layers)
        deferred ? layer.sound.stop_deferred() : layer.sound.stop();
}

bool SoundEvent::playing() const
{
    return std::ranges::any_of(m_layers, [](const Layer& layer) { return layer.sound._feedback() != nullptr; });
}

float SoundEvent::play(u32 moment, IGameObject* whose, const Fvector& at)
{
    float longest = 0.f;
    for (Moment& one : m_moments)
    {
        if (one.when != moment)
            continue;
        ref_sound& sound = one.sounds[one.takes.next(u32(one.sounds.size()))];
        sound.play_at_pos(whose, at);
        if (!sound._feedback())
            continue;
        settle_in(sound);
        const float speed = pitch(one.shape, &Number::aim) * (1.f + ::Random.randFs(one.vary_pitch));
        sound.set_frequency(speed);
        sound.set_volume(m_volume * gain(one.shape, &Number::aim) *
            decibels_to_gain(-::Random.randF(one.vary_level)));
        longest = std::max(longest, sound.get_length_sec() / std::max(speed, EPS_L));
    }
    return longest;
}

bool SoundEvent::playing(u32 moment) const
{
    return std::ranges::any_of(m_moments, [moment](const Moment& one) {
        return one.when == moment &&
            std::ranges::any_of(one.sounds, [](const ref_sound& sound) { return sound._feedback() != nullptr; });
    });
}

void SoundEvent::run(bool running)
{
    if (std::exchange(m_running, running) == running)
        return;
    ScopeLock lock(&running_events_lock);
    if (running)
        running_events.push_back(this);
    else
        std::erase(running_events, this);
}

void SoundEvent::move_on(float seconds)
{
    for (Number& one : m_numbers)
        one.now += (one.aim - one.now) * (one.settles > 0.f ? 1.f - std::exp(-seconds / one.settles) : 1.f);
    for (const Layer& layer : m_layers)
    {
        layer.sound.set_volume(m_volume * gain(layer.shape, &Number::now));
        layer.sound.set_frequency(pitch(layer.shape, &Number::now));
    }
    if (m_heard && m_heard->sound._feedback())
        m_heard->sound._feedback()->set_ai_hearing(m_heard_from, m_volume);
}

void SoundEvent::step(float seconds)
{
    ScopeLock lock(&running_events_lock);
    for (SoundEvent* event : running_events)
        event->move_on(seconds);
}
