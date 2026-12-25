#pragma once
#include "creature/ai/monsters/state.h"
#include "item/HandsHold.h"

class CBaseMonster;
class Vampirism;

class CStateBloodsuckerVampireExecute : public CState
{
    using inherited = CState;

    CBaseMonster* const object;
    Vampirism& m_vampirism;

    enum
    {
        eActionPrepare,
        eActionContinue,
        eActionFire,
        eActionWaitTripleEnd,
        eActionCompleted
    } m_action;

    u32 time_vampire_started{};

    bool m_effector_activated{};
    HandsHold m_hands;

public:
    explicit CStateBloodsuckerVampireExecute(CBaseMonster* monster);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    void execute_vampire_prepare();
    void execute_vampire_continue();
    void execute_vampire_hit();

    void look_head();
    void show_hud();
    void cleanup();
};
