#pragma once
#include "ai/monsters/monster_state_manager.h"

class CController;

class CStateManagerController : public CMonsterStateManager<CController>
{
    using inherited = CMonsterStateManager<CController>;

public:
    CStateManagerController(CController* obj);
    ~CStateManagerController() override;

    void reinit() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_control_start_conditions(ControlCom::EControlType type) override;
};
