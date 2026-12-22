#pragma once
#include "ai/monsters/monster_state_manager.h"

class CCat;

class CStateManagerCat : public CMonsterStateManager<CCat>
{
    using inherited = CMonsterStateManager<CCat>;

    u32 m_rot_jump_last_time;

public:
    CStateManagerCat(CCat* obj);
    ~CStateManagerCat() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
