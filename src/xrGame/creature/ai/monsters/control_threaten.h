#pragma once
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_com_defs.h"

struct SControlThreatenData : public ControlCom::IComData
{
    shared_str animation;
    float time;
};

class CControlThreaten : public CControl_ComCustom<SControlThreatenData>
{
    using inherited = CControl_ComCustom<SControlThreatenData>;

public:
    void reinit() override;
    void update_schedule() override;
    void on_event(ControlCom::EEventType, ControlCom::IEventData*) override;
    void activate() override;
    void on_release() override;
    bool check_start_conditions() override;
};
