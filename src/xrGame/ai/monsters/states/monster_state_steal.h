#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterSteal : public CState<_Object>
{
    static constexpr float STEAL_MIN_DISTANCE = 4.f;
    static constexpr float STEAL_MAX_DISTANCE = 15.f;
    static constexpr float STEAL_MAX_PATH_ANGLE = PI_DIV_6;

private:
    using inherited = CState<_Object>;

public:
    CStateMonsterSteal(_Object* obj);

    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
    bool check_start_conditions() override;

private:
    bool check_conditions();
};

#include "monster_state_steal_inline.h"
