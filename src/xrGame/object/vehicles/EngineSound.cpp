// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/EngineSound.h"

#include "object/GameObject.h"
#include "object/carried_sounds.h"
#include "object/vehicles/DriveTrain.h"
#include "xrXms/xms_assets.h"

namespace
{
constexpr float turns_a_minute = 30.f / PI; // in a radian a second
} // namespace

EngineSound::EngineSound(CGameObject& object, const CInifile& config, const pcstr section, const float torque_at)
    : m_object(object)
{
    SoundEvent::Form form;
    if (config.line_exist(section, "snd_volume"))
    {
        form = SoundEvent::form(config.r_string(section, "snd_name"));
        if (form.file.empty())
        {
            // An engine nobody has described is one recording that goes faster with the turns.
            const float turns = g_vehicle_sound->pitch_turns * torque_at * turns_a_minute;
            for (SoundEvent::Form::Layer& layer : form.layers)
                layer.shape.pitches.push_back({"rpm", {{0.f, g_vehicle_sound->pitch.x}, {turns, g_vehicle_sound->pitch.y}}});
            form.settles = 0.f;
        }
        const auto moment = [&](const pcstr when, const pcstr key, const pcstr usual) {
            const pcstr sound = READ_IF_EXISTS(&config, r_string, section, key, usual);
            const bool described = std::ranges::any_of(form.moments, [when](const auto& one) { return one.when == when; });
            if (sound && !described)
                form.moments.push_back({.when = when, .sounds = {sound}});
        };
        moment("start", "engine_start", g_vehicle_sound->start.c_str());
        moment("stop", "engine_stop", g_vehicle_sound->stop.c_str());
        moment("gear", "transmission_switch", nullptr);
        m_start_share = READ_IF_EXISTS(&config, r_float, section, "engine_sound_start_dellay", m_start_share);
        m_place = READ_IF_EXISTS(&config, r_fvector3, section, "relative_pos", m_place);
    }
    else
        Msg("! [%s] the engine is silent: there is no [%s] with snd_volume", object.cNameSect().c_str(), section);

    m_event.create(form);
    m_event.set_size(1.f);
    m_rpm = m_event.number("rpm");
    m_load = m_event.number("load");
    m_speed = m_event.number("speed");
    m_slip = m_event.number("slip");
    m_gear = m_event.number("gear");
    m_starts = m_event.moment("start");
    m_stops = m_event.moment("stop");
    m_shifts = m_event.moment("gear");
}

EngineSound::~EngineSound() { m_event.destroy(); }

// Answers how many seconds it lasts.
float EngineSound::play(const u32 moment)
{
    const float seconds = m_event.play(moment, &m_object, carried_place(m_object, m_place));
    carry_sound(m_event, m_object, m_place);
    return seconds;
}

void EngineSound::run()
{
    m_event.start(&m_object, carried_place(m_object, m_place));
    carry_sound(m_event, m_object, m_place);
}

void EngineSound::tell(const DriveTrain& train, const float speed, const float rolls)
{
    m_event.set(m_rpm, train.turns() * turns_a_minute);
    m_event.set(m_gear, float(train.gear()));
    m_event.set(m_load, train.load());
    m_event.set(m_speed, speed);
    m_event.set(m_slip, _abs(_abs(rolls) - speed));
}

void EngineSound::follow(const DriveTrain& train, const float speed, const float rolls)
{
    const bool was_running = m_state == State::Starts || m_state == State::Runs;
    if (train.runs() != was_running)
    {
        if (train.runs())
        {
            m_state = State::Starts;
            m_heard_at = Device.fTimeGlobal + play(m_starts) * m_start_share;
        }
        else
        {
            m_state = State::Ends;
            m_event.stop(true);
            play(m_stops);
        }
    }
    if (m_shifted != train.shifts() && !silent())
        play(m_shifts);
    m_shifted = train.shifts();

    if (m_state == State::Ends && !m_event.playing(m_stops))
        m_state = State::Silent;
    if (!train.runs())
        return;

    tell(train, speed, rolls);
    if (m_state == State::Starts)
    {
        const bool started = !m_event.playing(m_starts);
        if (!m_event.playing() && (started || m_heard_at < Device.fTimeGlobal))
            run();
        if (started)
            m_state = State::Runs;
    }
}
