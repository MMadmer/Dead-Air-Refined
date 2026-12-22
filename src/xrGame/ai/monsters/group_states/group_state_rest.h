#pragma once

#include "ai/monsters/state.h"
#include "EntityCondition.h"
#include "ai/monsters/states/state_data.h"
template <typename _Object>
class CStateGroupRest : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    u32 time_for_life;
    u32 time_for_sleep;

public:
    CStateGroupRest(_Object* obj);
    ~CStateGroupRest() override;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_rest_inline.h"
