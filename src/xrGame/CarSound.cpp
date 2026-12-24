#include "StdAfx.h"
#ifdef DEBUG
#include "PHDebug.h"
#endif
#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "carried_sounds.h"
#include "Include/xrRender/Kinematics.h"

#include "xrPhysics/IPHWorld.h"

namespace
{
constexpr float TURNS_A_MINUTE = 30.f / PI; // in a radian a second
}

CCar::SCarSound::SCarSound(CCar* car) : eCarSound(), engine_start_share(0.f), engine_start_delay(0), time_state_start(0)
{
    pcar = car;
    relative_pos.set(0.f, 0.5f, -1.f);
}

CCar::SCarSound::~SCarSound() {}
void CCar::SCarSound::Init()
{
    eCarSound = sndOff;
    const CInifile* ini = smart_cast<IKinematics*>(pcar->Visual())->LL_UserData();
    if (!ini->section_exist("car_sound") || !ini->line_exist("car_sound", "snd_volume"))
    {
        Msg("! Car doesn't contain sound params");
        return;
    }

    SoundEvent::Form form = SoundEvent::form(ini->r_string("car_sound", "snd_name"));
    if (form.file.empty())
    {
        // An engine nobody has described is one recording that goes faster with the turns.
        const float turns = 1.5f * pcar->m_torque_rpm * TURNS_A_MINUTE;
        for (SoundEvent::Form::Layer& layer : form.layers)
            layer.shape.pitches.push_back({ "rpm", { { 0.f, 0.5f }, { turns, 1.25f } } });
        form.settles = 0.f;
    }
    const auto moment = [&](pcstr when, pcstr key, pcstr usual) {
        pcstr sound = READ_IF_EXISTS(ini, r_string, "car_sound", key, usual);
        const bool described = std::ranges::any_of(form.moments, [when](const auto& one) { return one.when == when; });
        if (sound && !described)
            form.moments.push_back({ .when = when, .sounds = { sound } });
    };
    moment("start", "engine_start", "car" DELIMITER "test_car_start");
    moment("stop", "engine_stop", "car" DELIMITER "test_car_stop");
    moment("gear", "transmission_switch", nullptr);

    engine.create(form);
    engine.set_size(1.f);
    rpm = engine.number("rpm");
    load = engine.number("load");
    speed = engine.number("speed");
    slip = engine.number("slip");
    gear = engine.number("gear");
    starts = engine.moment("start");
    stops = engine.moment("stop");
    shifts = engine.moment("gear");

    engine_start_share = READ_IF_EXISTS(ini, r_float, "car_sound", "engine_sound_start_dellay", 0.25f);
    if (ini->line_exist("car_sound", "relative_pos"))
        relative_pos.set(ini->r_fvector3("car_sound", "relative_pos"));
}

// Answers how many seconds it lasts.
float CCar::SCarSound::Play(u32 moment)
{
    VERIFY(!physics_world()->Processing());
    const float seconds = engine.play(moment, pcar, carried_place(*pcar, relative_pos));
    carry_sound(engine, *pcar, relative_pos);
    return seconds;
}

void CCar::SCarSound::StartEngine()
{
    VERIFY(!physics_world()->Processing());
    TellEngine();
    engine.start(pcar, carried_place(*pcar, relative_pos));
    carry_sound(engine, *pcar, relative_pos);
}

void CCar::SCarSound::TellEngine()
{
    const float turns = pcar->m_current_rpm;
    engine.set(rpm, turns * TURNS_A_MINUTE);
    engine.set(gear, float(pcar->m_current_transmission_num));
    if (load != SoundEvent::NONE)
    {
        // What it gives of what it could at these turns.
        const float pressed = pcar->e_state_drive == neutral ? pcar->m_power_neutral_factor : pcar->DrivePedal();
        const float could = pcar->Parabola(turns);
        engine.set(load, could > EPS_L ? clampr(pcar->m_current_engine_power * pressed / could, 0.f, 1.f) : 0.f);
    }
    if (speed == SoundEvent::NONE && slip == SoundEvent::NONE)
        return;
    Fvector velocity;
    pcar->m_pPhysicsShell->get_LinearVel(velocity);
    const float metres = velocity.magnitude();
    engine.set(speed, metres);
    if (!pcar->m_driving_wheels.empty())
    {
        const float rolled = pcar->DriveWheelsMeanAngleRate() * pcar->m_driving_wheels.front().pwheel->radius;
        engine.set(slip, _abs(_abs(rolled) - metres));
    }
}

void CCar::SCarSound::UpdateStarting()
{
    VERIFY(!physics_world()->Processing());
    if (engine.playing())
        UpdateDrive();
    else if (time_state_start + engine_start_delay < Device.dwTimeGlobal)
        StartEngine();

    if (!engine.playing(starts))
        Drive();
}
void CCar::SCarSound::UpdateStoping()
{
    VERIFY(!physics_world()->Processing());
    if (!engine.playing(stops))
        SwitchOff();
}
void CCar::SCarSound::UpdateStalling()
{
    if (!engine.playing(stops))
        SwitchOff();
}
void CCar::SCarSound::UpdateDrive()
{
    VERIFY(!physics_world()->Processing());
    TellEngine();
}
void CCar::SCarSound::SwitchState(ESoundState new_state)
{
    eCarSound = new_state;
    time_state_start = Device.dwTimeGlobal;
}
void CCar::SCarSound::Update()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound == sndOff)
        return;

    switch (eCarSound)
    {
    case sndStarting: UpdateStarting(); break;
    case sndDrive: UpdateDrive(); break;
    case sndStalling: UpdateStalling(); break;
    case sndStoping: UpdateStalling(); break;
    }
}

void CCar::SCarSound::SwitchOn() { pcar->processing_activate(); }
void CCar::SCarSound::Destroy()
{
    SwitchOff();
    engine.destroy();
}

void CCar::SCarSound::SwitchOff()
{
    eCarSound = sndOff;
    pcar->processing_deactivate();
}

void CCar::SCarSound::Start()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound == sndOff)
        SwitchOn();
    SwitchState(sndStarting);
    engine_start_delay = u32(iFloor(Play(starts) * 1000.f * engine_start_share));
}

void CCar::SCarSound::Stall()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound == sndOff)
        return;
    SwitchState(sndStalling);
    engine.stop(true);
    Play(stops);
}

void CCar::SCarSound::Stop()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound == sndOff)
        return;
    SwitchState(sndStoping);
    engine.stop(true);
    Play(stops);
}

void CCar::SCarSound::Drive()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound == sndOff)
        SwitchOn();
    SwitchState(sndDrive);
    if (!engine.playing())
        StartEngine();
}
void CCar::SCarSound::TransmissionSwitch()
{
    VERIFY(!physics_world()->Processing());
    if (eCarSound != sndOff)
        Play(shifts);
}
