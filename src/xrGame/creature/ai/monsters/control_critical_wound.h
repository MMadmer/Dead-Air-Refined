#pragma once
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_com_defs.h"

struct SControlCriticalWoundData : public ControlCom::IComData
{
    LPCSTR animation;
};

class CControlCriticalWound : public CControl_ComCustom<SControlCriticalWoundData>
{
    using inherited = CControl_ComCustom<SControlCriticalWoundData>;

public:
    void on_event(ControlCom::EEventType, ControlCom::IEventData*) override;
    void activate() override;
    void on_release() override;
    bool check_start_conditions() override;
};
