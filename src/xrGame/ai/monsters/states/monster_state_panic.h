#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterPanic : public CState<_Object>
{
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterPanic(_Object* obj);
    ~CStateMonsterPanic() override;

    void initialize() override;
    void reselect_state() override;
    void check_force_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_panic_inline.h"
