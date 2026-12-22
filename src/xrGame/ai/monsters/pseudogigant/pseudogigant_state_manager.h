#pragma once
#include "ai/monsters/monster_state_manager.h"

class CPseudoGigant;

class CStateManagerGigant : public CMonsterStateManager<CPseudoGigant>
{
    using inherited = CMonsterStateManager<CPseudoGigant>;

public:
    CStateManagerGigant(CPseudoGigant* monster);
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
