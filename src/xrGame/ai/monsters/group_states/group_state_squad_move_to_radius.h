#pragma once
#include "ai/monsters/state.h"
#include "ai/monsters/states/state_data.h"

template <typename _Object>
class CStateGroupSquadMoveToRadiusEx : public CState<_Object>
{
    using inherited = CState<_Object>;

protected:
    SStateDataMoveToPointEx data;

public:
    CStateGroupSquadMoveToRadiusEx(_Object* obj) : inherited(obj, &data) {}
    ~CStateGroupSquadMoveToRadiusEx() override {}
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

template <typename _Object>
class CStateGroupSquadMoveToRadius : public CState<_Object>
{
    using inherited = CState<_Object>;

protected:
    SStateDataMoveToPointEx data;

public:
    CStateGroupSquadMoveToRadius(_Object* obj) : inherited(obj, &data) {}
    ~CStateGroupSquadMoveToRadius() override {}
    void initialize() override;
    void execute() override;
    bool check_completion() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_squad_move_to_radius_inline.h"
