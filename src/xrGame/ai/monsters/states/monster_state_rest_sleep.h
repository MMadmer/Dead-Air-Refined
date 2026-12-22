#pragma once

#include "ai/monsters/state.h"
#include "ai_debug.h"

template <typename _Object>
class CStateMonsterRestSleep : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterRestSleep(_Object* obj);
    ~CStateMonsterRestSleep() override;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_rest_sleep_inline.h"
