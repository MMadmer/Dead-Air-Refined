#pragma once
#include "ai/monsters/monster_state_manager.h"

class CBurer;

class CStateManagerBurer : public CMonsterStateManager<CBurer>
{
    using inherited = CMonsterStateManager<CBurer>;

public:
    CStateManagerBurer(CBurer* monster);
    void execute() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
