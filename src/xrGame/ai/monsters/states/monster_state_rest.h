#pragma once

#include "ai/monsters/state.h"
#include "EntityCondition.h"

template <typename _Object>
class CStateMonsterRest : public CState<_Object>
{
    static constexpr u32 TIME_IDLE = 60000;

protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    u32 time_last_fun;
    u32 time_idle_selected;

public:
    CStateMonsterRest(_Object* obj);
    ~CStateMonsterRest() override;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_rest_inline.h"
