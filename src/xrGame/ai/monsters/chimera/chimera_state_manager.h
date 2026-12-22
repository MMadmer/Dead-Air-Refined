#pragma once
#include "ai/monsters/monster_state_manager.h"

class CChimera;

class CStateManagerChimera : public CMonsterStateManager<CChimera>
{
private:
    using inherited = CMonsterStateManager<CChimera>;

public:
    CStateManagerChimera(CChimera* obj);
    ~CStateManagerChimera() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
