#pragma once
#include "ai/monsters/monster_state_manager.h"

class CAI_Bloodsucker;

class CStateManagerBloodsucker : public CMonsterStateManager<CAI_Bloodsucker>
{
    using inherited = CMonsterStateManager<CAI_Bloodsucker>;

public:
    CStateManagerBloodsucker(CAI_Bloodsucker* monster);
    void execute() override;
    void update() override;
    void drag_object();
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_vampire();
};
