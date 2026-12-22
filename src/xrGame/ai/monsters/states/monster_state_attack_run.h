#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterAttackRun : public CState<_Object>
{
    using inherited = CState<_Object>;

    TTime m_time_path_rebuild;

public:
    IC CStateMonsterAttackRun(_Object* obj) : inherited(obj), m_time_path_rebuild(0) {}
    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
    bool check_start_conditions() override;
};

#include "monster_state_attack_run_inline.h"
