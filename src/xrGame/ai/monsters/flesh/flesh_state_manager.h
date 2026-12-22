#pragma once
#include "ai/monsters/monster_state_manager.h"

class CAI_Flesh;

class CStateManagerFlesh : public CMonsterStateManager<CAI_Flesh>
{
    using inherited = CMonsterStateManager<CAI_Flesh>;

public:
    CStateManagerFlesh(CAI_Flesh* monster);
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
