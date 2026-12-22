#pragma once
#include "ai/monsters/monster_state_manager.h"

class CZombie;

class CStateManagerZombie : public CMonsterStateManager<CZombie>
{
    using inherited = CMonsterStateManager<CZombie>;

public:
    CStateManagerZombie(CZombie* obj);
    ~CStateManagerZombie() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
