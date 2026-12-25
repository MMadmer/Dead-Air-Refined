// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrSound/SoundEvent.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;
class CInifile;
class DriveTrain;

// What is heard of a vehicle's engine: its start and its end, the gears, and the engine itself between them
// (docs/dead-air/MODDING.md, "Vehicles"). It follows the engine and is told nothing.
class EngineSound
{
public:
    // `torque_at`: the turns of the greatest torque, which the pitch of a plain recording goes by.
    EngineSound(CGameObject& object, const CInifile& config, pcstr section, float torque_at);
    ~EngineSound();

    // Once a frame. Metres a second: how fast the vehicle goes, and how fast its driven wheels roll.
    void follow(const DriveTrain& train, float speed, float rolls);
    bool silent() const { return m_state == State::Silent; }

private:
    enum class State : u8
    {
        Silent,
        Starts,
        Runs,
        Ends,
    };

    void tell(const DriveTrain& train, float speed, float rolls);
    float play(u32 moment);
    void run();

    CGameObject& m_object;
    SoundEvent m_event;
    // Its numbers and moments.
    u32 m_rpm, m_load, m_speed, m_slip, m_gear;
    u32 m_starts, m_stops, m_shifts;
    Fvector m_place{0.f, 0.5f, -1.f}; // in the frame of the object
    float m_start_share{0.25f}; // of the sound of its start, after which the engine itself is heard
    float m_heard_at{}; // s: when that is
    u32 m_shifted{};
    State m_state{};
};
