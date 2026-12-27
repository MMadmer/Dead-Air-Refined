#pragma once

#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CControlMovementBase : public CControl_ComBase
{
    using inherited = CControl_ComBase;

    using VELOCITY_MAP = xr_map<u32, SVelocityParam>;
    VELOCITY_MAP m_velocities;

    float m_velocity;
    float m_accel;

public:
    void load(LPCSTR section) override;

    void reinit() override;
    void update_frame() override;

    void load_velocity(LPCSTR section, LPCSTR line, u32 param);
    SVelocityParam& get_velocity(u32 velocity_id);

    void stop();
    void stop_accel();
    void set_velocity(float val, bool max_acc = false);
    void set_accel(float val) { m_accel = val; }
    // What the body is asked to go by, and how quickly it comes to it.
    float velocity() const { return m_velocity; }
    float accel() const { return m_accel; }
    // services
    float get_velocity_from_path();
};
