#pragma once
#include "ai/monsters/monster_state_manager.h"

class CAI_Boar;

class CStateManagerBoar : public CMonsterStateManager<CAI_Boar>
{
    using inherited = CMonsterStateManager<CAI_Boar>;

public:
    CStateManagerBoar(CAI_Boar* monster);

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
