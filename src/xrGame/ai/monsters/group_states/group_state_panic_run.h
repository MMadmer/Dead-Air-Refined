#pragma once

template <typename _Object>
class CStateGroupPanicRun : public CState<_Object>
{
    static constexpr u32 MIN_UNSEEN_TIME = 15000;
    static constexpr float MIN_DIST_TO_ENEMY = 15.f;

private:
    using inherited = CState<_Object>;

public:
    CStateGroupPanicRun(_Object* obj) : inherited(obj) {}
    ~CStateGroupPanicRun() override {}
    void initialize() override;
    void execute() override;

    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_panic_run_inline.h"
