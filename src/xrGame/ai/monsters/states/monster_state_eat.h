#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterEat : public CState<_Object>
{
    static constexpr u32 TIME_NOT_HUNGRY = 20000;

protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    const CEntityAlive* corpse;

    u32 m_time_last_eat;

public:
    CStateMonsterEat(_Object* obj);
    ~CStateMonsterEat() override;

    void reinit() override;
    void initialize() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override;

    void reselect_state() override;
    void setup_substates() override;
    bool check_completion() override;
    bool check_start_conditions() override;

private:
    bool hungry();
};

#include "monster_state_eat_inline.h"
