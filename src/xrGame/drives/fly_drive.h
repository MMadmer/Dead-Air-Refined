// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Flies to where the ways of the ground end, straight through the air and past what stands in it (flight.h): high on its
// way, low at the ends of it. Nothing of the ground stops it, and the body is no character of the physics. Its section may
// say how it flies:
//
//   fly_speed, fly_slowest_speed    = <m/s>: with a slowest one it cannot hang in one place and circles there
//   fly_thrust                      = <m/s2>
//   fly_turn                        = <radians a second>
//   fly_height, fly_low_height      = <metres over the ground>
//   fly_sound                       = <a sound event>, by the numbers of FlightNumbers
//   perch_range                     = <metres>: with nothing to do it sits on a perch of the level so near
#pragma once

#include "drives/ground_drive.h"
#include "flight.h"

#include "xrSound/SoundEvent.h"
#include "xrNav/FlightBody.h"
#include "xrEngine/Feel_Touch.h"

struct BodyFrame;

class FlyDrive final : public GroundDrive
{
    CFlight m_flight;
    SoundEvent m_sound;
    FlightNumbers m_numbers;
    bool m_sounds{};

    float m_height{};
    float m_low{};
    float m_perch_range{};

    bool m_comes_down{};
    bool m_rests{};
    float m_rested{}; // s, without a way
    float m_looks_for_perch{}; // once it has rested so long
    std::optional<Fvector> m_stop; // where it comes to a stand
    std::optional<u32> m_end; // the node it comes down over, once it is so near

    void begin(bool flies);
    void lead(float dt);
    void rest();
    void sound();
    [[nodiscard]] bool can_hang() const { return m_flight.body.model.slowest <= 0.f; }
    // In one place, where it turns as it is asked.
    [[nodiscard]] bool hangs() const { return can_hang() && m_flight.in_air() && m_flight.speed() < EPS_L; }
    // The nearest place of the level's graph under a place in the air.
    [[nodiscard]] Fvector ground(const Fvector& below) const;

public:
    using GroundDrive::GroundDrive;

    void load(pcstr section) override;
    void reinit() override;
    void spawned() override;
    void enter() override;
    void leave() override { gone(); }
    void placed() override;
    void gone() override;
    void update() override;
    Fvector follow(float dt) override;
    [[nodiscard]] bool held_up() const override { return false; }

    [[nodiscard]] Fmatrix looking(float yaw, float pitch) const override;
    void stand(const Fvector& place, float yaw, float pitch) override;
    [[nodiscard]] BodyFrame frame() const override;
    [[nodiscard]] std::optional<float> yaw() const override;
    [[nodiscard]] bool finds_own_way() const override { return true; }
    [[nodiscard]] const CFlight* flight() const override { return &m_flight; }

    // For who leads it besides its way; an attack is flown to its end.
    CFlight& flyer() { return m_flight; }
    // To the ground at the end of its way, or under it when that is far, to sit there; or on with its way.
    void come_down(bool down);
    [[nodiscard]] bool landed() const { return m_comes_down && m_flight.sits(); }
};
