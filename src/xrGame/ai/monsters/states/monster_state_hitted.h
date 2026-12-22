#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterHitted : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterHitted(_Object* obj);
    ~CStateMonsterHitted() override;

    void reselect_state() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_hitted_inline.h"
