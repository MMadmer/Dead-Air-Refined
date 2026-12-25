#pragma once

#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_com_defs.h"

struct SControlMovementData : public ControlCom::IComData
{
    float velocity_target;
    float acc;
};

class CControlMovement : public CControl_ComPure<SControlMovementData>
{
    using inherited = CControl_ComPure<SControlMovementData>;

    float m_velocity_current;

public:
    virtual void reinit();
    virtual void update_frame();

    float velocity_current() { return m_velocity_current; }
    float velocity_target() { return m_data.velocity_target; }
    // return object's real velocity
    float real_velocity();
};
