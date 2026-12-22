#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateGroupPanic : public CState<_Object>
{
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateGroupPanic(_Object* obj);
    ~CStateGroupPanic() override;

    void initialize() override;
    void reselect_state() override;
    void check_force_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_panic_inline.h"
