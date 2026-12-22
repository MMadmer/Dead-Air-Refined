#pragma once
#include "ai/monsters/monster_state_manager.h"

class CAI_Dog;

class CStateManagerDog : public CMonsterStateManager<CAI_Dog>
{
    using inherited = CMonsterStateManager<CAI_Dog>;

public:
    CStateManagerDog(CAI_Dog* monster);
    void execute() override;
    bool check_eat();
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
