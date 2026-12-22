#pragma once
#include "action_planner.h"
#include "property_evaluator_const.h"

class CUIMapWnd;
class CUICustomMap;
class CUILevelMap;

class CMapActionPlanner : public CActionPlanner<CUIMapWnd, true>
{
private:
    using inherited = CActionPlanner<CUIMapWnd, true>;

public:
    CMapActionPlanner();
    ~CMapActionPlanner() override;
    void setup(CUIMapWnd* object) override;
    LPCSTR object_name() const override;
};
