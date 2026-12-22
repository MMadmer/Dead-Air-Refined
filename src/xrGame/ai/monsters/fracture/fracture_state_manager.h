#pragma once
#include "ai/monsters/monster_state_manager.h"

class CFracture;

class CStateManagerFracture : public CMonsterStateManager<CFracture>
{
    using inherited = CMonsterStateManager<CFracture>;

public:
    CStateManagerFracture(CFracture* obj);
    ~CStateManagerFracture() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
