#pragma once
#include "ai/monsters/state.h"
#include "ai/monsters/ai_monster_defs.h"
#include "xrEngine/Feel_Touch.h"

class CStateMonsterAttackMoveToHomePoint : public CState
{
protected:
    using inherited = CState;

    u32 m_target_node{};
    Fvector m_target_pos{};
    bool m_skip_camp{};
    TTime m_selected_target_time{};

public:
    using inherited::inherited;

    void initialize() override;
    void finalize() override;
    void critical_finalize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    void select_target();
    void clean();
};
