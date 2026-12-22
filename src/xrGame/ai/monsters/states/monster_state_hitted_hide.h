#pragma once

template <typename _Object>
class CStateMonsterHittedHide : public CState<_Object>
{
    static constexpr float GOOD_DISTANCE_IN_COVER = 15.f;
    static constexpr float MIN_HIDE_TIME = 3.f;

private:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterHittedHide(_Object* obj) : inherited(obj) {}
    ~CStateMonsterHittedHide() override {}
    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
    bool check_start_conditions() override;
};

#include "monster_state_hitted_hide_inline.h"
