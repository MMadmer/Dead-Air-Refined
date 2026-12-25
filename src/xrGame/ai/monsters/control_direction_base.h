#pragma once
#include "control_combase.h"
#include "xrEngine/Feel_Touch.h"

class CControlDirectionBase : public CControl_ComBase
{
    using inherited = CControl_ComBase;

    u32 m_time_last_faced;
    u32 m_delay;

public:
    struct SAxis
    {
        float target;
        float acceleration;
        float speed_target;

        void init()
        {
            target = 0;
            speed_target = 0;
            acceleration = flt_max;
        }
    } m_heading, m_pitch;

public:
    void reinit() override;
    void update_frame() override;

    void use_path_direction(bool reversed = false);

    virtual void face_target(const Fvector& position, u32 delay = 0, float add_yaw = 0.f);
    virtual void face_target(const IGameObject* obj, u32 delay = 0, float add_yaw = 0.f);
    IC void set_delay(u32 delay) { m_delay = delay; }
    void set_heading_speed(float value, bool force = false);
    void set_heading(float value, bool force = false);

    IC const SAxis& heading() { return m_heading; }
};
