#pragma once
#include "ai/monsters/state.h"
#include "state_data.h"

template <typename _Object>
class CStateMonsterLookToPoint : public CState<_Object>
{
    using inherited = CState<_Object>;

    SStateDataLookToPoint data;

public:
    CStateMonsterLookToPoint(_Object* obj);
    ~CStateMonsterLookToPoint() override;

    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
};

#include "state_look_point_inline.h"
