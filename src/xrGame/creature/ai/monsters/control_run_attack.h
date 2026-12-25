#pragma once
#include "creature/ai/monsters/control_combase.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/ai/monsters/control_com_defs.h"

class CControlRunAttack : public CControl_ComCustom<>
{
    float m_min_dist{};
    float m_max_dist{};

    u32 m_min_delay{};
    u32 m_max_delay{};

    u32 m_time_next_attack{};

    xr_vector<MotionID> m_motions; // it does not run at anybody without one

public:
    void take(xr_vector<MotionID> motions) { m_motions = std::move(motions); }

    void load(LPCSTR section) override;
    void reinit() override;

    void on_event(ControlCom::EEventType, ControlCom::IEventData*) override;
    void activate() override;
    void on_release() override;
    bool check_start_conditions() override;
};
