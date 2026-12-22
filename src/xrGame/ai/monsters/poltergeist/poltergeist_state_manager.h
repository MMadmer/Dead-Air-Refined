#pragma once
#include "ai/monsters/monster_state_manager.h"

class CPoltergeist;

class CStateManagerPoltergeist : public CMonsterStateManager<CPoltergeist>
{
    using inherited = CMonsterStateManager<CPoltergeist>;

public:
    CStateManagerPoltergeist(CPoltergeist* obj);
    ~CStateManagerPoltergeist() override;

    void reinit() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
private:
    u32 time_next_flame_attack;
    u32 time_next_tele_attack;
    u32 time_next_scare_attack;

    void polter_attack();
};
