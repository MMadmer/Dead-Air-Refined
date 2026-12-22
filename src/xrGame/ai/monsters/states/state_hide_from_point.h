#pragma once
#include "ai/monsters/state.h"
#include "state_data.h"

template <typename _Object>
class CStateMonsterHideFromPoint : public CState<_Object>
{
    using inherited = CState<_Object>;

    SStateHideFromPoint data;

public:
    CStateMonsterHideFromPoint(_Object* obj) : inherited(obj, &data) {}
    ~CStateMonsterHideFromPoint() override {}
    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
};

#include "state_hide_from_point_inline.h"
