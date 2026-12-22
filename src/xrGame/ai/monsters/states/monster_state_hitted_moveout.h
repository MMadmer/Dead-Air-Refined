#pragma once

#include "detail_path_manager.h"

template <typename _Object>
class CStateMonsterHittedMoveOut : public CState<_Object>
{
    static constexpr float DIST_TO_PATH_END = 1.5f;
    static constexpr float DIST_TO_HIT_POINT = 3.f;

private:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    struct
    {
        Fvector position;
        u32 node;
    } target;

public:
    CStateMonsterHittedMoveOut(_Object* obj) : inherited(obj) {}
    ~CStateMonsterHittedMoveOut() override {}
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
private:
    void select_target();
};

#include "monster_state_hitted_moveout_inline.h"
