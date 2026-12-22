#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterEating : public CState<_Object>
{
    static constexpr u32 TIME_TO_EAT = 20000;

protected:
    using inherited = CState<_Object>;

    CEntityAlive* corpse;
    u32 time_last_eat;

public:
    CStateMonsterEating(_Object* obj);
    ~CStateMonsterEating() override;

    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override;

    bool check_start_conditions() override;
    bool check_completion() override;
};

#include "monster_state_eat_eat_inline.h"
