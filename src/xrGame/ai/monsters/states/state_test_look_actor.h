#pragma once
#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterLookActor : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterLookActor(_Object* obj) : inherited(obj) {}
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

template <typename _Object>
class CStateMonsterTurnAwayFromActor : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonsterTurnAwayFromActor(_Object* obj) : inherited(obj) {}
    virtual void execute();
};

template <typename _Object>
class CStateMonstertTestIdle : public CState<_Object>
{
    using inherited = CState<_Object>;

public:
    CStateMonstertTestIdle(_Object* obj) : inherited(obj) {}
    virtual void execute();
};

#include "state_test_look_actor_inline.h"
