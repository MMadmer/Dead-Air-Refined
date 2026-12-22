#pragma once
#include "ai/monsters/monster_state_manager.h"

class CSnork;

class CStateManagerSnork : public CMonsterStateManager<CSnork>
{
private:
    using inherited = CMonsterStateManager<CSnork>;

public:
    CStateManagerSnork(CSnork* obj);
    ~CStateManagerSnork() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
