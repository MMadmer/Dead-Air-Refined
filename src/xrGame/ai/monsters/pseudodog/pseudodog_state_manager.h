#pragma once
#include "ai/monsters/monster_state_manager.h"

class CAI_PseudoDog;

class CStateManagerPseudodog : public CMonsterStateManager<CAI_PseudoDog>
{
    using inherited = CMonsterStateManager<CAI_PseudoDog>;

public:
    CStateManagerPseudodog(CAI_PseudoDog* monster);
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
