#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterRestWalkGraph : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterRestWalkGraph(_Object* obj);
    ~CStateMonsterRestWalkGraph() override;

    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_rest_walk_graph_inline.h"
