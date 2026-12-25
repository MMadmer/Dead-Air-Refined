// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Hangs over the ground it goes by, now higher, now lower, and nothing on its way stops it: the body is no character of
// the physics. Its section may say the heights and how it changes them: Height_Min, Height_Max (metres),
// Height_Change_Min_Time, Height_Change_Max_Time (ms), Height_Change_Velocity.
#pragma once

#include "drives/ground_drive.h"
#include "xrEngine/Feel_Touch.h"

struct BodyFrame;

class HoverDrive final : public GroundDrive
{
    float m_lowest{};
    float m_highest{};
    float m_change_speed{};
    u32 m_change_min_time{};
    u32 m_change_max_time{};

    Fvector m_ground{};
    Fvector m_velocity{};
    float m_height{};
    float m_height_ahead{};
    u32 m_next_change{};

    [[nodiscard]] Fvector place() const { return {m_ground.x, m_ground.y + m_height, m_ground.z}; }
    void go(float dt);
    void change_height(float dt);
    void rise_from_here();
    // Low over the ground, from where it rises anew.
    void sink();

public:
    using GroundDrive::GroundDrive;

    void load(pcstr section) override;
    void reinit() override;
    void spawned() override { leave_physics(); }
    void enter() override;
    void leave() override;
    void placed() override { rise_from_here(); }
    Fvector follow(float dt) override;
    [[nodiscard]] bool held_up() const override { return false; }
    [[nodiscard]] BodyFrame frame() const override;

    // What it hangs over.
    [[nodiscard]] const Fvector& ground() const { return m_ground; }
    // The height it goes up or down to.
    [[nodiscard]] float height_ahead() const { return m_height_ahead; }
};
