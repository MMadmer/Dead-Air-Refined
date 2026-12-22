#pragma once

template <typename _Object>
class CStateMonsterPanicRun : public CState<_Object>
{
    static constexpr u32 MIN_UNSEEN_TIME = 15000;
    static constexpr float MIN_DIST_TO_ENEMY = 15.f;

    using inherited = CState<_Object>;

public:
    CStateMonsterPanicRun(_Object* obj) : inherited(obj) {}
    ~CStateMonsterPanicRun() override {}
    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
};

#include "monster_state_panic_run_inline.h"
