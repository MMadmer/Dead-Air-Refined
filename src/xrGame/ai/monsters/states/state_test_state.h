#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterTestState : public CState<_Object>
{
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;
    using inherited::object;

public:
    CStateMonsterTestState(_Object* obj);
    virtual void reselect_state();
    virtual void setup_substates();
    virtual void remove_links(IGameObject* object) { inherited::remove_links(object); }
};

template <typename _Object>
class CStateMonsterTestCover : public CState<_Object>
{
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    u32 m_last_node;

public:
    CStateMonsterTestCover(_Object* obj);
    void initialize() override;
    void check_force_state() override;
    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "state_test_state_inline.h"
