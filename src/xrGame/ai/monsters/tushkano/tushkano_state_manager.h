#pragma once
#include "ai/monsters/monster_state_manager.h"

class CTushkano;

class CStateManagerTushkano : public CMonsterStateManager<CTushkano>
{
    using inherited = CMonsterStateManager<CTushkano>;

public:
    CStateManagerTushkano(CTushkano* obj);
    ~CStateManagerTushkano() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
